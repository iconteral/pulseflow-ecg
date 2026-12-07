package com.pulseflow.ecg.ui

import androidx.compose.foundation.layout.*
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.pulseflow.ecg.ble.EcgBleManager
import com.pulseflow.ecg.model.ConnectionState
import com.pulseflow.ecg.model.EcgFrame
import com.pulseflow.ecg.model.RhythmClass
import com.pulseflow.ecg.ui.components.EcgScopeCanvas
import com.pulseflow.ecg.ui.components.ScallopBpmBadge
import kotlinx.coroutines.delay

@Composable
fun EcgScreen(
    bleManager: EcgBleManager,
    onRequestBlePermissions: () -> Unit
) {
    val connState by bleManager.state.collectAsState()
    var latestFrame by remember { mutableStateOf<EcgFrame?>(null) }
    var beatPulse by remember { mutableStateOf(false) }
    var notch60 by remember { mutableStateOf(false) }
    var monitorMode by remember { mutableStateOf(false) }
    var gain by remember { mutableFloatStateOf(1.0f) }

    val ringBuffer = remember { FloatArray(1000) }
    var writePtr by remember { mutableIntStateOf(0) }
    var renderTick by remember { mutableLongStateOf(0L) }

    LaunchedEffect(bleManager) {
        bleManager.frames.collect { frame ->
            latestFrame = frame
            for (s in frame.samplesMv) {
                ringBuffer[writePtr] = s
                writePtr = (writePtr + 1) % ringBuffer.size
            }
            renderTick++
            if (frame.rPeak) {
                beatPulse = true
            }
        }
    }

    LaunchedEffect(beatPulse) {
        if (beatPulse) {
            delay(200)
            beatPulse = false
        }
    }

    val f = latestFrame
    Scaffold(
        containerColor = MaterialTheme.colorScheme.surface
    ) { padding ->
        Column(
            modifier = Modifier
                .fillMaxSize()
                .padding(padding)
                .verticalScroll(rememberScrollState())
                .padding(16.dp),
            verticalArrangement = Arrangement.spacedBy(14.dp)
        ) {
            // Top Expressive Header
            Surface(
                shape = RoundedCornerShape(28.dp),
                color = MaterialTheme.colorScheme.surfaceContainer
            ) {
                Row(
                    modifier = Modifier.fillMaxWidth().padding(horizontal = 18.dp, vertical = 14.dp),
                    horizontalArrangement = Arrangement.SpaceBetween,
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    Column {
                        Text("PulseFlow ECG", fontWeight = FontWeight.ExtraBold, fontSize = 20.sp)
                        Text(
                            text = when (connState) {
                                ConnectionState.Connected -> "BLE 已连接 · 250 Hz DSP"
                                ConnectionState.Scanning -> "正在扫描 PulseFlow-ECG..."
                                ConnectionState.Connecting -> "正在建立 GATT 连接..."
                                ConnectionState.Disconnected -> "未连接设备"
                            },
                            fontSize = 12.sp,
                            color = MaterialTheme.colorScheme.onSurfaceVariant
                        )
                    }
                    Button(
                        shape = RoundedCornerShape(999.dp),
                        onClick = {
                            if (connState == ConnectionState.Connected) bleManager.disconnect()
                            else onRequestBlePermissions()
                        }
                    ) {
                        Text(if (connState == ConnectionState.Connected) "断开" else "连接 BLE")
                    }
                }
            }

            // Hero BPM Scallop Card
            Surface(
                shape = RoundedCornerShape(32.dp),
                color = MaterialTheme.colorScheme.primaryContainer,
                modifier = Modifier.fillMaxWidth()
            ) {
                Column(
                    modifier = Modifier.padding(20.dp),
                    horizontalAlignment = Alignment.CenterHorizontally,
                    verticalArrangement = Arrangement.spacedBy(10.dp)
                ) {
                    ScallopBpmBadge(bpm = if (f?.leadOff == false) f.bpm else 0, beatPulse = beatPulse)
                    AssistChip(
                        onClick = {},
                        label = { Text((f?.rhythm ?: RhythmClass.Calibrating).label) }
                    )
                    Text(
                        text = "信号质量 SQI: ${f?.sqi ?: 0}%",
                        fontSize = 13.sp,
                        fontWeight = FontWeight.Bold,
                        color = MaterialTheme.colorScheme.onPrimaryContainer
                    )
                }
            }

            // Oscilloscope
            Surface(
                shape = RoundedCornerShape(28.dp),
                color = MaterialTheme.colorScheme.surfaceContainer,
                modifier = Modifier.fillMaxWidth()
            ) {
                Column(modifier = Modifier.padding(14.dp), verticalArrangement = Arrangement.spacedBy(10.dp)) {
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        FilterChip(
                            selected = !notch60,
                            onClick = { notch60 = false; bleManager.sendControl(0x01, 50) },
                            label = { Text("50 Hz") }
                        )
                        FilterChip(
                            selected = notch60,
                            onClick = { notch60 = true; bleManager.sendControl(0x01, 60) },
                            label = { Text("60 Hz") }
                        )
                        FilterChip(
                            selected = !monitorMode,
                            onClick = { monitorMode = false; bleManager.sendControl(0x02, 0) },
                            label = { Text("诊断") }
                        )
                        FilterChip(
                            selected = monitorMode,
                            onClick = { monitorMode = true; bleManager.sendControl(0x02, 1) },
                            label = { Text("监护") }
                        )
                    }
                    // Consume renderTick to trigger 25 Hz canvas refresh
                    key(renderTick) {
                        EcgScopeCanvas(ringBuffer = ringBuffer, writePtr = writePtr, gain = gain)
                    }
                }
            }

            // HRV Bento Grid
            Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                MetricTile("RR 间期", "${f?.lastRrMs ?: "--"} ms", Modifier.weight(1f))
                MetricTile("SDNN", "${f?.let { String.format("%.1f", it.sdnnMs) } ?: "--"} ms", Modifier.weight(1f))
            }
            Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                MetricTile("RMSSD", "${f?.let { String.format("%.1f", it.rmssdMs) } ?: "--"} ms", Modifier.weight(1f))
                MetricTile("pNN50", "${f?.pnn50 ?: "--"} %", Modifier.weight(1f))
            }
        }
    }
}

@Composable
private fun MetricTile(label: String, value: String, modifier: Modifier = Modifier) {
    Surface(
        shape = RoundedCornerShape(24.dp),
        color = MaterialTheme.colorScheme.surfaceContainer,
        modifier = modifier
    ) {
        Column(modifier = Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
            Text(label, fontSize = 12.sp, color = MaterialTheme.colorScheme.onSurfaceVariant)
            Text(value, fontSize = 24.sp, fontWeight = FontWeight.Bold, fontFamily = FontFamily.Monospace)
        }
    }
}
