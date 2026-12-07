package com.pulseflow.ecg.ui.theme

import android.os.Build
import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.*
import androidx.compose.runtime.Composable
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.unit.dp

private val ExpressiveDarkScheme = darkColorScheme(
    primary = Color(0xFFFF758F),
    onPrimary = Color(0xFF59001A),
    primaryContainer = Color(0xFF5E142B),
    onPrimaryContainer = Color(0xFFFFD9E0),
    secondary = Color(0xFF6BE8B4),
    onSecondary = Color(0xFF003824),
    secondaryContainer = Color(0xFF0D4B34),
    onSecondaryContainer = Color(0xFFB9F8DB),
    tertiary = Color(0xFFFFCF70),
    surface = Color(0xFF120E11),
    surfaceContainer = Color(0xFF221B20),
    surfaceContainerHigh = Color(0xFF2C232A),
    onSurface = Color(0xFFF5EAEF),
    onSurfaceVariant = Color(0xFFC9B7C0)
)

private val ExpressiveLightScheme = lightColorScheme(
    primary = Color(0xFFC8234C),
    onPrimary = Color.White,
    primaryContainer = Color(0xFFFFD9E0),
    onPrimaryContainer = Color(0xFF400011),
    secondary = Color(0xFF0F6E4A),
    onSecondary = Color.White,
    secondaryContainer = Color(0xFFB9F8DB),
    onSecondaryContainer = Color(0xFF002114),
    tertiary = Color(0xFF8B5C00),
    surface = Color(0xFFFFF8F9),
    surfaceContainer = Color(0xFFF7E6EA),
    surfaceContainerHigh = Color(0xFFF1DCE1),
    onSurface = Color(0xFF23181C),
    onSurfaceVariant = Color(0xFF5D4A51)
)

private val ExpressiveShapes = Shapes(
    small = RoundedCornerShape(14.dp),
    medium = RoundedCornerShape(22.dp),
    large = RoundedCornerShape(28.dp),
    extraLarge = RoundedCornerShape(32.dp)
)

@Composable
fun PulseFlowTheme(
    darkTheme: Boolean = isSystemInDarkTheme(),
    dynamicColor: Boolean = true,
    content: @Composable () -> Unit
) {
    val colorScheme = when {
        dynamicColor && Build.VERSION.SDK_INT >= Build.VERSION_CODES.S -> {
            val ctx = LocalContext.current
            if (darkTheme) dynamicDarkColorScheme(ctx) else dynamicLightColorScheme(ctx)
        }
        darkTheme -> ExpressiveDarkScheme
        else -> ExpressiveLightScheme
    }

    MaterialTheme(
        colorScheme = colorScheme,
        shapes = ExpressiveShapes,
        content = content
    )
}
