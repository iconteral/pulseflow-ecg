package com.pulseflow.ecg.ui.components

import androidx.compose.animation.core.*
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.StrokeJoin
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlin.math.PI
import kotlin.math.cos
import kotlin.math.sin

@Composable
fun EcgScopeCanvas(
    ringBuffer: FloatArray,
    writePtr: Int,
    gain: Float,
    modifier: Modifier = Modifier
) {
    val traceColor = Color(0xFF6BE8B4)
    val gridMinor = Color(0xFF6BE8B4).copy(alpha = 0.07f)
    val gridMajor = Color(0xFF6BE8B4).copy(alpha = 0.16f)

    Box(
        modifier = modifier
            .fillMaxWidth()
            .height(260.dp)
            .clip(RoundedCornerShape(24.dp))
            .background(Color(0xFF0A0D0E))
    ) {
        Canvas(modifier = Modifier.fillMaxSize()) {
            val w = size.width
            val h = size.height
            val step = 28f

            var x = 0f
            var col = 0
            while (x < w) {
                drawLine(if (col % 5 == 0) gridMajor else gridMinor, Offset(x, 0f), Offset(x, h), 1f)
                x += step; col++
            }
            var y = 0f
            var row = 0
            while (y < h) {
                drawLine(if (row % 5 == 0) gridMajor else gridMinor, Offset(0f, y), Offset(w, y), 1f)
                y += step; row++
            }

            val n = ringBuffer.size
            val eraseGap = (n * 0.025f).toInt().coerceAtLeast(10)
            val midY = h * 0.56f
            val pxPerMv = h * 0.28f * gain

            val path = Path()
            var penDown = false
            for (i in 0 until n) {
                val dist = (i - writePtr + n) % n
                if (dist < eraseGap) {
                    penDown = false
                    continue
                }
                val px = (i.toFloat() / n) * w
                val py = midY - ringBuffer[i] * pxPerMv
                if (!penDown) {
                    path.moveTo(px, py)
                    penDown = true
                } else {
                    path.lineTo(px, py)
                }
            }
            drawPath(
                path = path,
                color = traceColor,
                style = Stroke(width = 3.5f, cap = StrokeCap.Round, join = StrokeJoin.Round)
            )
        }
    }
}

@Composable
fun ScallopBpmBadge(
    bpm: Int,
    beatPulse: Boolean,
    modifier: Modifier = Modifier
) {
    val scale by animateFloatAsState(
        targetValue = if (beatPulse) 1.09f else 1.0f,
        animationSpec = spring(dampingRatio = Spring.DampingRatioMediumBouncy, stiffness = Spring.StiffnessMedium),
        label = "bpmSpring"
    )
    val primary = MaterialTheme.colorScheme.primary
    val onContainer = MaterialTheme.colorScheme.onPrimaryContainer

    Box(modifier = modifier.size(168.dp), contentAlignment = Alignment.Center) {
        Canvas(modifier = Modifier.fillMaxSize()) {
            val cx = size.width / 2f
            val cy = size.height / 2f
            val baseR = size.minDimension * 0.41f * scale
            val lobeAmp = size.minDimension * 0.045f * scale
            val lobes = 12
            val path = Path()
            val steps = 120
            for (i in 0..steps) {
                val theta = (i.toFloat() / steps) * 2.0 * PI
                val r = baseR + lobeAmp * sin(lobes * theta).toFloat()
                val px = cx + r * cos(theta).toFloat()
                val py = cy + r * sin(theta).toFloat()
                if (i == 0) path.moveTo(px, py) else path.lineTo(px, py)
            }
            path.close()
            drawPath(path, color = primary.copy(alpha = 0.24f))
        }
        Column(horizontalAlignment = Alignment.CenterHorizontally) {
            Text(
                text = if (bpm > 0) "$bpm" else "--",
                fontSize = 52.sp,
                fontWeight = FontWeight.Bold,
                fontFamily = FontFamily.Monospace,
                color = onContainer
            )
            Text(
                text = "BPM",
                fontSize = 12.sp,
                fontWeight = FontWeight.ExtraBold,
                color = onContainer.copy(alpha = 0.8f)
            )
        }
    }
}
