package com.tuempresa.xperiaplayemu

import android.app.Activity
import android.app.AlertDialog
import android.content.Context
import android.os.Build
import android.view.WindowManager
import android.widget.Toast

object InGameMenu {

    fun applyNotchMode(activity: Activity, fillNotch: Boolean) {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P) {
            val lp = activity.window.attributes
            lp.layoutInDisplayCutoutMode = if (fillNotch) {
                WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES
            } else {
                WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_NEVER
            }
            activity.window.attributes = lp
        }
    }

    fun show(
        activity: Activity,
        gamepadView: GamepadOverlayView,
        onAnalogChanged: (Boolean) -> Unit,
        onVibrateChanged: (Boolean) -> Unit,
        onHideBars: () -> Unit
    ) {
        val prefs = activity.getSharedPreferences("XperiaEmuPrefs", Context.MODE_PRIVATE)
        var analogOn = prefs.getBoolean("ps1_analog", true)
        var vibOn = prefs.getBoolean("vibrate", false)
        var notchOn = prefs.getBoolean("fullscreen_notch", true)

        val options = arrayOf(
            if (analogOn) "🎮 Modo DualShock Analógico: ENCENDIDO" else "🎮 Modo DualShock Analógico: APAGADO",
            if (vibOn) "📳 Vibración de Botones: ENCENDIDO" else "📳 Vibración de Botones: APAGADO",
            if (notchOn) "📱 Pantalla Completa (Cubrir Cámara/Notch): SÍ" else "📱 Pantalla Completa (Cubrir Cámara/Notch): NO",
            "📐 Editar Posición y Tamaño de Controles",
            "🔄 Restablecer Controles por Defecto"
        )

        val dialog = AlertDialog.Builder(activity)
            .setTitle("Ajustes del Emulador")
            .setItems(options) { _, which ->
                when (which) {
                    0 -> {
                        analogOn = !analogOn
                        prefs.edit().putBoolean("ps1_analog", analogOn).apply()
                        onAnalogChanged(analogOn)
                        Toast.makeText(activity, if (analogOn) "Joysticks DualShock Encendidos" else "Joysticks Apagados", Toast.LENGTH_SHORT).show()
                    }
                    1 -> {
                        vibOn = !vibOn
                        prefs.edit().putBoolean("vibrate", vibOn).apply()
                        onVibrateChanged(vibOn)
                        Toast.makeText(activity, if (vibOn) "Vibración Activada" else "Vibración Desactivada", Toast.LENGTH_SHORT).show()
                    }
                    2 -> {
                        notchOn = !notchOn
                        prefs.edit().putBoolean("fullscreen_notch", notchOn).apply()
                        applyNotchMode(activity, notchOn)
                        Toast.makeText(activity, if (notchOn) "Pantalla extendida sobre cámara" else "Respetando borde de cámara", Toast.LENGTH_SHORT).show()
                    }
                    3 -> gamepadView.startEditMode()
                    4 -> { gamepadView.resetToDefaultPositions(loadSaved = false); gamepadView.saveLayout() }
                }
                onHideBars()
            }
            .setNegativeButton("Volver al Juego") { _, _ -> onHideBars() }
            .setOnDismissListener { onHideBars() }
            .create()

        dialog.show()
        onHideBars()
    }
}
