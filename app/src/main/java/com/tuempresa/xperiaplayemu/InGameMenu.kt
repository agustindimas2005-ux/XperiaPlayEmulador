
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
        initialAnalogMode: Boolean,
        onAnalogChanged: (Boolean) -> Boolean,
        onVibrateChanged: (Boolean) -> Unit,
        onRgb32Changed: (Boolean) -> Unit,
        enhancedResolutionAvailable: Boolean,
        onEnhancedResolutionChanged: (Boolean) -> Unit,
        initialShaderFlags: Int,
        initialAspectRatio: Int,
        onAspectRatioChanged: (Int) -> Unit,
        onShaderFlagsChanged: (Int) -> Unit,
        onQuickSave: () -> Unit,
        onQuickLoad: () -> Unit,
        onRestartGame: () -> Unit,
        onHideBars: () -> Unit
    ) {
        val prefs = activity.getSharedPreferences(
            "XperiaEmuPrefs",
            Context.MODE_PRIVATE
        )

        var analogOn = initialAnalogMode
        var vibOn = prefs.getBoolean("vibrate", false)
        var notchOn = prefs.getBoolean("fullscreen_notch", true)
        var rgb32On = prefs.getBoolean("ps1_rgb32", true)
        var enhancedResolutionOn = prefs.getBoolean("ps1_enhanced_resolution_2x", false)
        var shaderFlags = initialShaderFlags
        var aspectRatio = initialAspectRatio.coerceIn(0, 2)

        val options = arrayOf(
            if (analogOn) {
                "🎮 Modo DualShock Analógico: ENCENDIDO"
            } else {
                "🎮 Modo DualShock Analógico: APAGADO"
            },

            if (vibOn) {
                "📳 Vibración de Botones: ENCENDIDO"
            } else {
                "📳 Vibración de Botones: APAGADO"
            },

            if (notchOn) {
                "📱 Pantalla Completa (Cubrir Cámara/Notch): SÍ"
            } else {
                "📱 Pantalla Completa (Cubrir Cámara/Notch): NO"
            },

            if (rgb32On) {
                "🎨 RGB32 Output (PS1): ENCENDIDO"
            } else {
                "🎨 RGB32 Output (PS1): APAGADO"
            },

            if (!enhancedResolutionAvailable) {
                "✨ Resolución Mejorada 2X: NO DISPONIBLE EN ESTE CORE"
            } else if (enhancedResolutionOn) {
                "✨ Resolución Mejorada 2X: ACTIVADA"
            } else {
                "✨ Resolución Mejorada 2X: DESACTIVADA"
            },

            "📐 Relación de aspecto: " + arrayOf("4:3 Original PS1", "16:9 Panorámica", "Pantalla completa")[aspectRatio],
            "🎨 Shaders y Filtros Gráficos",
            "📐 Editar Posición y Tamaño de Controles",
            "💾 Guardar Estado Rápido",
            "📂 Cargar Estado Rápido",
            "🔁 Reiniciar Juego",
        )

        val dialog = AlertDialog.Builder(activity)
            .setTitle("Ajustes del Emulador")
            .setItems(options) { _, which ->

                when (which) {
                    0 -> {
                        // Reflejar el modo que el core confirmó como aplicado,
                        // no solo el valor que se acaba de guardar en preferencias.
                        val requestedAnalogMode = !analogOn
                        analogOn = onAnalogChanged(requestedAnalogMode)
                        prefs.edit()
                            .putBoolean("ps1_analog", analogOn)
                            .apply()

                        Toast.makeText(
                            activity,
                            if (analogOn) {
                                "Joysticks DualShock Encendidos"
                            } else {
                                "Joysticks Apagados"
                            },
                            Toast.LENGTH_SHORT
                        ).show()
                    }

                    1 -> {
                        vibOn = !vibOn
                        prefs.edit()
                            .putBoolean("vibrate", vibOn)
                            .apply()

                        onVibrateChanged(vibOn)

                        Toast.makeText(
                            activity,
                            if (vibOn) {
                                "Vibración Activada"
                            } else {
                                "Vibración Desactivada"
                            },
                            Toast.LENGTH_SHORT
                        ).show()
                    }

                    2 -> {
                        notchOn = !notchOn
                        prefs.edit()
                            .putBoolean("fullscreen_notch", notchOn)
                            .apply()

                        applyNotchMode(activity, notchOn)

                        Toast.makeText(
                            activity,
                            if (notchOn) {
                                "Pantalla extendida sobre cámara"
                            } else {
                                "Respetando borde de cámara"
                            },
                            Toast.LENGTH_SHORT
                        ).show()
                    }

                    3 -> {
                        rgb32On = !rgb32On

                        prefs.edit()
                            .putBoolean("ps1_rgb32", rgb32On)
                            .apply()

                        onRgb32Changed(rgb32On)

                        // Mostrar el aviso después de cerrar el menú principal.
                        activity.window.decorView.post {
                            if (!activity.isFinishing) {
                                AlertDialog.Builder(activity)
                                    .setTitle("RGB32 Output")
                                    .setMessage(
                                        if (rgb32On) {
                                            "RGB32 ha quedado ACTIVADO.\n\n" +
                                            "Para aplicar el cambio, cierra este juego " +
                                            "y vuelve a iniciarlo.\n\n" +
                                            "La configuración se ha guardado."
                                        } else {
                                            "RGB32 ha quedado DESACTIVADO.\n\n" +
                                            "Para aplicar el cambio, cierra este juego " +
                                            "y vuelve a iniciarlo.\n\n" +
                                            "La configuración se ha guardado."
                                        }
                                    )
                                    .setPositiveButton("Entendido", null)
                                    .show()
                            }
                        }
                    }

                    4 -> {
                        if (!enhancedResolutionAvailable) {
                            Toast.makeText(
                                activity,
                                "Este core no incluye el plugin gráfico NEON necesario para la resolución 2X.",
                                Toast.LENGTH_LONG
                            ).show()
                        } else {
                            enhancedResolutionOn = !enhancedResolutionOn
                            prefs.edit()
                                .putBoolean("ps1_enhanced_resolution_2x", enhancedResolutionOn)
                                .apply()
                            onEnhancedResolutionChanged(enhancedResolutionOn)
                            Toast.makeText(
                                activity,
                                if (enhancedResolutionOn) {
                                    "Resolución interna 2X activada. Mejora principalmente los polígonos 3D; fondos, textos y elementos 2D pueden cambiar muy poco."
                                } else {
                                    "Resolución mejorada 2X desactivada."
                                },
                                Toast.LENGTH_LONG
                            ).show()
                        }
                    }

                    5 -> {
                        val ratios = arrayOf("4:3 — Original PS1 (predeterminada)", "16:9 — Panorámica", "Pantalla completa — Ocupar toda la pantalla")
                        AlertDialog.Builder(activity)
                            .setTitle("Relación de aspecto")
                            .setSingleChoiceItems(ratios, aspectRatio) { dialog, selected ->
                                aspectRatio = selected
                                onAspectRatioChanged(selected)
                                Toast.makeText(activity, "Relación de aspecto: " + ratios[selected], Toast.LENGTH_SHORT).show()
                                dialog.dismiss()
                                onHideBars()
                            }
                            .setNegativeButton("Cancelar") { dialog, _ -> dialog.dismiss(); onHideBars() }
                            .show()
                    }

                    6 -> {
                        val names = arrayOf(
                            "FXAA — Suavizado de bordes",
                            "CRT Scanlines — Líneas horizontales",
                            "CRT RGB Mask — Fósforos RGB",
                            "CRT Curvature — Curvatura sutil",
                            "CRT Aperture Grille — Rejilla vertical",
                            "Sony Trinitron cálido — Fósforo cálido",
                            "Sony Trinitron frío — Fósforo frío",
                            "Definición — Nitidez moderada",
                            "Saturación — Colores intensos",
                            "Niebla — Atmósfera de terror",
                            "CRT PVM — Monitor profesional",
                            "CRT Sony 2000 — Rejilla clásica"
                        )
                        val bits = intArrayOf(1, 2, 4, 8, 16, 32, 64, 128, 256, 512, 1024, 2048)
                        val checked = BooleanArray(bits.size) { (shaderFlags and bits[it]) != 0 }
                        var pendingFlags = shaderFlags
                        AlertDialog.Builder(activity)
                            .setTitle("Shaders y Filtros Gráficos")
                            .setMultiChoiceItems(names, checked) { _, which, isChecked ->
                                pendingFlags = if (isChecked) pendingFlags or bits[which] else pendingFlags and bits[which].inv()
                            }
                            .setPositiveButton("Aplicar") { _, _ ->
                                shaderFlags = pendingFlags
                                prefs.edit().putInt("ps1_shader_flags", shaderFlags).putBoolean("ps1_fxaa", (shaderFlags and 1) != 0).apply()
                                onShaderFlagsChanged(shaderFlags)
                                Toast.makeText(activity, "Filtros gráficos actualizados.", Toast.LENGTH_SHORT).show()
                                onHideBars()
                            }
                            .setNegativeButton("Cancelar") { _, _ -> onHideBars() }
                            .show()
                    }

                    7 -> gamepadView.startEditMode()

                    8 -> onQuickSave()

                    9 -> onQuickLoad()

                    10 -> onRestartGame()

                }

                onHideBars()
            }
            .setNegativeButton("Volver al Juego") { _, _ ->
                onHideBars()
            }
            .setOnDismissListener {
                onHideBars()
            }
            .create()

        dialog.show()
        onHideBars()
    }
}
