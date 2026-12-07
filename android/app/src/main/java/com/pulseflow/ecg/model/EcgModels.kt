package com.pulseflow.ecg.model

import java.nio.ByteBuffer
import java.nio.ByteOrder

enum class RhythmClass(val label: String) {
    Calibrating("等待信号校准"),
    NormalSinus("正常窦性心律"),
    Bradycardia("窦性心动过缓"),
    Tachycardia("窦性心动过速"),
    Irregular("心律不齐提醒"),
    Artifact("运动伪影干扰"),
    LeadOff("导联脱落");

    companion object {
        fun fromCode(code: Int): RhythmClass = entries.getOrElse(code) { Calibrating }
    }
}

data class EcgFrame(
    val leadOff: Boolean,
    val rPeak: Boolean,
    val artifact: Boolean,
    val notch60Hz: Boolean,
    val monitorMode: Boolean,
    val bpm: Int,
    val sqi: Int,
    val pnn50: Int,
    val rhythm: RhythmClass,
    val lastRrMs: Int,
    val sdnnMs: Float,
    val rmssdMs: Float,
    val samplesMv: FloatArray
) {
    companion object {
        fun parse(bytes: ByteArray): EcgFrame? {
            if (bytes.size < 32) return null
            val buf = ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN)
            val flags = buf.get().toInt() and 0xFF
            val bpm = buf.get().toInt() and 0xFF
            val sqi = buf.get().toInt() and 0xFF
            val pnn50 = buf.get().toInt() and 0xFF
            val rhythmCode = buf.get().toInt() and 0xFF
            buf.get() // reserved
            val rr = buf.short.toInt() and 0xFFFF
            val sdnn = (buf.short.toInt() and 0xFFFF) / 10f
            val rmssd = (buf.short.toInt() and 0xFFFF) / 10f
            val samples = FloatArray(10) { buf.short / 100f }
            return EcgFrame(
                leadOff = (flags and 0x01) != 0,
                rPeak = (flags and 0x02) != 0,
                artifact = (flags and 0x04) != 0,
                notch60Hz = (flags and 0x08) != 0,
                monitorMode = (flags and 0x10) != 0,
                bpm = bpm,
                sqi = sqi,
                pnn50 = pnn50,
                rhythm = RhythmClass.fromCode(rhythmCode),
                lastRrMs = rr,
                sdnnMs = sdnn,
                rmssdMs = rmssd,
                samplesMv = samples
            )
        }
    }
}

enum class ConnectionState { Disconnected, Scanning, Connecting, Connected }
