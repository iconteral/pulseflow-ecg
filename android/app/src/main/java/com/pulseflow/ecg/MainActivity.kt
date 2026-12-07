package com.pulseflow.ecg

import android.Manifest
import android.os.Build
import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.result.contract.ActivityResultContracts
import com.pulseflow.ecg.ble.EcgBleManager
import com.pulseflow.ecg.ui.EcgScreen
import com.pulseflow.ecg.ui.theme.PulseFlowTheme

class MainActivity : ComponentActivity() {
    private lateinit var bleManager: EcgBleManager

    private val permissionLauncher = registerForActivityResult(
        ActivityResultContracts.RequestMultiplePermissions()
    ) { granted ->
        if (granted.values.all { it }) {
            bleManager.startScan()
        }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        enableEdgeToEdge()
        bleManager = EcgBleManager(this)

        setContent {
            PulseFlowTheme {
                EcgScreen(
                    bleManager = bleManager,
                    onRequestBlePermissions = { requestBleAndScan() }
                )
            }
        }
    }

    private fun requestBleAndScan() {
        val perms = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            arrayOf(Manifest.permission.BLUETOOTH_SCAN, Manifest.permission.BLUETOOTH_CONNECT)
        } else {
            arrayOf(Manifest.permission.ACCESS_FINE_LOCATION)
        }
        permissionLauncher.launch(perms)
    }

    override fun onDestroy() {
        super.onDestroy()
        bleManager.disconnect()
    }
}
