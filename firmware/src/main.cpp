#include <Arduino.h>
#include <esp_timer.h>
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEUtils.h>
#include <BLE2902.h>

#include "ecg_dsp.h"

// ================= Pinout (ESP32 DevKitC WROOM-32 + SparkFun AD8232) =================
constexpr int PIN_ECG_OUT  = 34; // ADC1_CH6 (Input only, Wi-Fi/BLE safe)
constexpr int PIN_LO_PLUS  = 32; // Lead-Off +
constexpr int PIN_LO_MINUS = 33; // Lead-Off -
constexpr int PIN_SDN      = 25; // Active-low Shutdown (HIGH = normal)

// ================= BLE GATT UUIDs =================
constexpr const char* kServiceUuid      = "6e400001-b5a3-f393-e0a9-e50e24dcca9e";
constexpr const char* kCharEcgDataUuid  = "6e400003-b5a3-f393-e0a9-e50e24dcca9e"; // Notify (32B)
constexpr const char* kCharControlUuid  = "6e400002-b5a3-f393-e0a9-e50e24dcca9e"; // Write (2B)

// ================= Packed 32-Byte BLE ECG Frame (25 Hz, 10 samples/frame) =================
#pragma pack(push, 1)
struct EcgBlePacket {
  uint8_t  flags;        // bit0: leadOff, bit1: rPeak, bit2: artifact, bit3: notch60Hz, bit4: monitorMode
  uint8_t  bpm;          // Heart rate (BPM)
  uint8_t  sqi;          // Signal Quality Index (0..100%)
  uint8_t  pnn50AndRhythm; // low 7 bits: pNN50 (0..100), or rhythm packed separately -> see below
  uint8_t  rhythm;       // ecg::RhythmClass
  uint8_t  reserved;     // alignment / future battery %
  uint16_t lastRrMs;     // Latest RR interval (ms)
  uint16_t sdnnX10;      // SDNN * 10 (ms)
  uint16_t rmssdX10;     // RMSSD * 10 (ms)
  int16_t  samples[10];  // Filtered ECG in 10 uV units (0.01 mV)
};
#pragma pack(pop)
static_assert(sizeof(EcgBlePacket) == 32, "EcgBlePacket must be exactly 32 bytes");

// ================= Globals =================
ecg::EcgProcessor gProcessor;
portMUX_TYPE gConfigMux = portMUX_INITIALIZER_UNLOCKED;

BLECharacteristic* gEcgChar = nullptr;
volatile bool gBleConnected = false;
TaskHandle_t gSampleTaskHandle = nullptr;

class EcgServerCallbacks : public BLEServerCallbacks {
  void onConnect(BLEServer* pServer) override {
    gBleConnected = true;
    Serial.println("[BLE] Client connected");
  }
  void onDisconnect(BLEServer* pServer) override {
    gBleConnected = false;
    Serial.println("[BLE] Client disconnected, restarting advertising");
    BLEDevice::startAdvertising();
  }
};

// Control Characteristic Protocol (Write 2 bytes):
// Byte 0: command (0x01 = set notch [50/60], 0x02 = set mode [0=Diag,1=Mon], 0x03 = reset DSP)
// Byte 1: parameter value
class ControlCallbacks : public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic* pChar) override {
    std::string val = pChar->getValue();
    if (val.empty()) return;
    uint8_t cmd = static_cast<uint8_t>(val[0]);
    uint8_t arg = (val.size() > 1) ? static_cast<uint8_t>(val[1]) : 0;

    portENTER_CRITICAL(&gConfigMux);
    if (cmd == 0x01) {
      float f = (arg == 60) ? 60.0f : 50.0f;
      gProcessor.configure(f, gProcessor.filterMode());
    } else if (cmd == 0x02) {
      ecg::FilterMode m = (arg == 1) ? ecg::FilterMode::Monitor : ecg::FilterMode::Diagnostic;
      gProcessor.configure(gProcessor.notchFreqHz(), m);
    } else if (cmd == 0x03) {
      gProcessor.reset();
    }
    portEXIT_CRITICAL(&gConfigMux);
  }
};

void IRAM_ATTR onSampleTimer(void* arg) {
  BaseType_t woken = pdFALSE;
  vTaskNotifyGiveFromISR(gSampleTaskHandle, &woken);
  if (woken) portYIELD_FROM_ISR();
}

void ecgSampleTask(void* param) {
  EcgBlePacket pkt{};
  int batchIdx = 0;
  bool peakInBatch = false;

  while (true) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);

    bool leadOff = (digitalRead(PIN_LO_PLUS) == HIGH) || (digitalRead(PIN_LO_MINUS) == HIGH);

    // 8x calibrated millivolt oversampling reduces ESP32 SAR ADC thermal & quantization noise
    uint32_t mvSum = 0;
    for (int i = 0; i < 8; i++) {
      mvSum += analogReadMilliVolts(PIN_ECG_OUT);
    }
    float adcMv = static_cast<float>(mvSum) * 0.125f;

    portENTER_CRITICAL(&gConfigMux);
    ecg::SampleResult res = gProcessor.processSample(adcMv, leadOff);
    ecg::Metrics m = gProcessor.metrics();
    bool is60Hz = (gProcessor.notchFreqHz() > 55.0f);
    bool isMon = (gProcessor.filterMode() == ecg::FilterMode::Monitor);
    portEXIT_CRITICAL(&gConfigMux);

    if (res.rPeakDetected) peakInBatch = true;
    pkt.samples[batchIdx++] = res.encodedUv10;

    if (batchIdx >= 10) {
      uint8_t flags = 0;
      if (res.leadOff)        flags |= (1 << 0);
      if (peakInBatch)        flags |= (1 << 1);
      if (res.motionArtifact) flags |= (1 << 2);
      if (is60Hz)             flags |= (1 << 3);
      if (isMon)              flags |= (1 << 4);

      pkt.flags          = flags;
      pkt.bpm            = m.bpm;
      pkt.sqi            = m.sqi;
      pkt.pnn50AndRhythm = m.pnn50;
      pkt.rhythm         = static_cast<uint8_t>(m.rhythm);
      pkt.reserved       = 0;
      pkt.lastRrMs       = m.lastRrMs;
      pkt.sdnnX10        = m.sdnnX10;
      pkt.rmssdX10       = m.rmssdX10;

      if (gBleConnected && gEcgChar != nullptr) {
        gEcgChar->setValue(reinterpret_cast<uint8_t*>(&pkt), sizeof(EcgBlePacket));
        gEcgChar->notify();
      }
      batchIdx = 0;
      peakInBatch = false;
    }
  }
}

void setup() {
  Serial.begin(115200);
  pinMode(PIN_LO_PLUS, INPUT);
  pinMode(PIN_LO_MINUS, INPUT);
  pinMode(PIN_SDN, OUTPUT);
  digitalWrite(PIN_SDN, HIGH);

  analogReadResolution(12);
  analogSetPinAttenuation(PIN_ECG_OUT, ADC_11db);

  // Default: 50 Hz notch + Diagnostic 0.5-40 Hz mode
  gProcessor.configure(50.0f, ecg::FilterMode::Diagnostic);

  // Initialize BLE Server
  BLEDevice::init("PulseFlow-ECG");
  BLEDevice::setMTU(64);
  BLEServer* pServer = BLEDevice::createServer();
  pServer->setCallbacks(new EcgServerCallbacks());

  BLEService* pService = pServer->createService(kServiceUuid);
  gEcgChar = pService->createCharacteristic(
    kCharEcgDataUuid,
    BLECharacteristic::PROPERTY_NOTIFY
  );
  gEcgChar->addDescriptor(new BLE2902());

  BLECharacteristic* pCtrlChar = pService->createCharacteristic(
    kCharControlUuid,
    BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_WRITE_NR
  );
  pCtrlChar->setCallbacks(new ControlCallbacks());

  pService->start();

  BLEAdvertising* pAdv = BLEDevice::getAdvertising();
  pAdv->addServiceUUID(kServiceUuid);
  pAdv->setScanResponse(true);
  pAdv->setMinPreferred(0x06); // Helps fast connection on Android/iOS
  BLEDevice::startAdvertising();

  // High-priority sampling task pinned to Core 1 (BLE stack runs on Core 0)
  xTaskCreatePinnedToCore(ecgSampleTask, "ECG_DSP", 6144, nullptr, 5, &gSampleTaskHandle, 1);

  esp_timer_handle_t sampleTimer;
  const esp_timer_create_args_t timerArgs = {
    .callback = &onSampleTimer,
    .arg = nullptr,
    .dispatch_method = ESP_TIMER_TASK,
    .name = "ecg_250hz",
    .skip_unhandled_events = true
  };
  esp_timer_create(&timerArgs, &sampleTimer);
  esp_timer_start_periodic(sampleTimer, 4000); // 4000 us = 250 Hz

  Serial.println("[PulseFlow-ECG] Ready (250 Hz DSP + BLE GATT)");
}

void loop() {
  vTaskDelay(pdMS_TO_TICKS(1000));
}
