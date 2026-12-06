
package com.tuempresa.ps1emu

import android.app.Activity
import android.app.AlertDialog
import android.content.Context
import android.os.Build
import android.view.WindowManager
import android.widget.Toast
import android.widget.LinearLayout
import android.widget.TextView
import android.widget.SeekBar
import android.widget.CheckBox
import android.widget.Button
import android.widget.ScrollView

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
        initialColorDepth: Int,
        initialDiagnosticSoftwareRenderer: Boolean,
        initialDiagnosticPGXP: Boolean,
        initialDiagnosticPGXPDepthBuffer: Boolean,
        initialDiagnosticSoftwareReadbacks: Boolean,
        initialDiagnosticTextureFilter: Int,
        onDiagnosticGraphicsChanged: (Boolean, Boolean, Boolean, Boolean, Int) -> Unit,
        onColorDepthChanged: (Int) -> Unit,
        initialInternalResolutionScale: Int,
        onInternalResolutionScaleChanged: (Int) -> Unit,
        initialShaderFlags: Int,
        initialAspectRatio: Int,
        onAspectRatioChanged: (Int) -> Unit,
        initialAudioEqGains: FloatArray,
        initialLimiterEnabled: Boolean,
        onAudioEqChanged: (Int, Float) -> Unit,
        onLimiterChanged: (Boolean) -> Unit,
        onShaderFlagsChanged: (Int) -> Unit,
        onQuickSave: () -> Unit,
        onQuickLoad: () -> Unit,
        onRestartGame: () -> Unit,
        onHideBars: () -> Unit
    ) {
        val prefs = activity.getSharedPreferences(
            "PS1EmuPrefs",
            Context.MODE_PRIVATE
        )

        var analogOn = initialAnalogMode
        var vibOn = prefs.getBoolean("vibrate", false)
        var notchOn = prefs.getBoolean("fullscreen_notch", true)
        var colorDepth = initialColorDepth.let { if (it == 0 || it == 16 || it == 24 || it == 32) it else 0 }
        var internalResolutionScale = initialInternalResolutionScale.coerceIn(1, 5)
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

            "🎨 Ajustes de color: " + (if (colorDepth == 0) "OFF" else "${colorDepth}-bit"),

            "✨ Resolución interna: " + (if (internalResolutionScale == 1) "Original (1X)" else "${internalResolutionScale}X"),

            "📐 Relación de aspecto: " + arrayOf("4:3 Original PS1", "16:9 Panorámica", "Pantalla completa")[aspectRatio],
            "🎨 Shaders y Filtros Gráficos",
            "🔊 Audio y Ecualización",
            "📐 Editar Posición y Tamaño de Controles",
            "💾 Guardar Estado Rápido",
            "📂 Cargar Estado Rápido",
            "🔁 Reiniciar Juego",
            "🧪 Diagnóstico gráfico: sombras / transparencias",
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
                        val depths = intArrayOf(0, 16, 24, 32)
                        val labels = arrayOf(
                            "OFF — True Color desactivado (predeterminado SwanStation)",
                            "16-bit — Color PS1 estándar",
                            "24-bit — True Color (8 bits por canal)",
                            "32-bit — Salida XRGB8888"
                        )
                        val selectedIndex = depths.indexOf(colorDepth).coerceAtLeast(0)
                        AlertDialog.Builder(activity)
                            .setTitle("Ajustes de color")
                            .setSingleChoiceItems(labels, selectedIndex) { dialog, selected ->
                                colorDepth = depths[selected]
                                onColorDepthChanged(colorDepth)
                                val note = when (colorDepth) {
                                    0 -> "No se fuerza True Color: SwanStation aplica su valor predeterminado (actualmente desactivado)."
                                    16 -> "Color PS1 estándar con True Color desactivado. El core conserva su formato de transporte de imagen."
                                    24 -> "True Color utiliza 8 bits por canal y puede causar incompatibilidades en algunos juegos."
                                    else -> "Salida XRGB8888 de 32 bits; el core utiliza 24 bits RGB útiles."
                                }
                                Toast.makeText(
                                    activity,
                                    (if (depths[selected] == 0) "Modo de color: OFF." else "Modo de color: ${depths[selected]}-bit.") + " Reinicia el juego para aplicar.\n" + note,
                                    Toast.LENGTH_LONG
                                ).show()
                                dialog.dismiss()
                                onHideBars()
                            }
                            .setNegativeButton("Cancelar") { dialog, _ -> dialog.dismiss(); onHideBars() }
                            .show()
                    }

                    4 -> {
                        val scales = arrayOf("Original (1X)", "2X", "3X", "4X", "5X")
                        AlertDialog.Builder(activity)
                            .setTitle("Resolución interna")
                            .setSingleChoiceItems(scales, internalResolutionScale - 1) { dialog, selected ->
                                internalResolutionScale = selected + 1
                                prefs.edit().putInt("ps1_internal_resolution_scale", internalResolutionScale).apply()
                                onInternalResolutionScaleChanged(internalResolutionScale)
                                Toast.makeText(
                                    activity,
                                    "Resolución interna: ${scales[selected]}. El cambio se aplica al siguiente fotograma de configuración del core.",
                                    Toast.LENGTH_LONG
                                ).show()
                                dialog.dismiss()
                                onHideBars()
                            }
                            .setNegativeButton("Cancelar") { dialog, _ -> dialog.dismiss(); onHideBars() }
                            .show()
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
                            "CRT Sony 2000 — Rejilla clásica",
                            "XVEE — Reconstrucción inteligente",
                            "XVEE Ligero V2 — Realce adaptativo"
                        )
                        val bits = intArrayOf(1, 2, 4, 8, 16, 32, 64, 128, 256, 512, 1024, 2048, 4096, 8192)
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

                    7 -> {
                        val labels = arrayOf("Graves — 100 Hz", "Medios bajos — 400 Hz", "Medios — 1 kHz", "Medios altos — 4 kHz", "Agudos — 10 kHz")
                        val values = initialAudioEqGains.copyOf(5)
                        val root = LinearLayout(activity).apply {
                            orientation = LinearLayout.VERTICAL
                            setPadding(24, 12, 24, 4)
                        }
                        val scroll = ScrollView(activity).apply { addView(root) }
                        val limiter = CheckBox(activity).apply {
                            text = "Limitador suave de picos (recomendado)"
                            isChecked = initialLimiterEnabled
                        }
                        root.addView(limiter)
                        val bars = ArrayList<SeekBar>()
                        for (i in labels.indices) {
                            root.addView(TextView(activity).apply { text = labels[i] })
                            val value = TextView(activity).apply { text = "%+.0f dB".format(values[i]) }
                            val bar = SeekBar(activity).apply {
                                max = 24
                                progress = (values[i].coerceIn(-12f, 12f) + 12f).toInt()
                            }
                            bar.setOnSeekBarChangeListener(object : SeekBar.OnSeekBarChangeListener {
                                override fun onProgressChanged(seekBar: SeekBar?, progress: Int, fromUser: Boolean) {
                                    value.text = "%+d dB".format(progress - 12)
                                }
                                override fun onStartTrackingTouch(seekBar: SeekBar?) {}
                                override fun onStopTrackingTouch(seekBar: SeekBar?) {}
                            })
                            root.addView(value)
                            root.addView(bar)
                            bars.add(bar)
                        }

                        // Restablece la interfaz a los valores de fábrica sin cerrar
                        // el diálogo; los cambios se guardan al pulsar "Aplicar".
                        root.addView(Button(activity).apply {
                            text = "Restablecer valores predeterminados"
                            setOnClickListener {
                                bars.forEach { it.progress = 12 }
                                limiter.isChecked = true
                                Toast.makeText(
                                    activity,
                                    "Valores predeterminados restaurados. Pulsa Aplicar para guardarlos.",
                                    Toast.LENGTH_SHORT
                                ).show()
                            }
                        })

                        AlertDialog.Builder(activity)
                            .setTitle("Audio y ecualización")
                            .setView(scroll)
                            .setPositiveButton("Aplicar") { _, _ ->
                                bars.forEachIndexed { index, bar ->
                                    onAudioEqChanged(index, (bar.progress - 12).toFloat())
                                }
                                onLimiterChanged(limiter.isChecked)
                                Toast.makeText(activity, "Ajustes de audio aplicados.", Toast.LENGTH_SHORT).show()
                                onHideBars()
                            }
                            .setNegativeButton("Cancelar") { _, _ -> onHideBars() }
                            .show()
                    }

                    8 -> gamepadView.startEditMode()

                    9 -> onQuickSave()

                    10 -> onQuickLoad()

                    11 -> onRestartGame()

                    12 -> {
                        val root = LinearLayout(activity).apply {
                            orientation = LinearLayout.VERTICAL
                            setPadding(28, 12, 28, 8)
                        }
                        val scroll = ScrollView(activity).apply { addView(root) }

                        fun addNote(noteText: String) {
                            root.addView(TextView(activity).apply {
                                text = noteText
                                textSize = 12f
                                setPadding(0, 2, 0, 10)
                            })
                        }
                        fun addToggle(labelText: String, checked: Boolean, noteText: String): CheckBox {
                            val box = CheckBox(activity).apply {
                                text = labelText
                                isChecked = checked
                                textSize = 14f
                            }
                            root.addView(box)
                            addNote(noteText)
                            return box
                        }

                        addNote("Prueba cada ajuste por separado en la misma zona de Chrono Cross. Guarda una partida antes de probar. Los cambios se conservan para los siguientes inicios.")
                        val software = addToggle(
                            "Renderizador Software (en lugar de Hardware/OpenGL)",
                            initialDiagnosticSoftwareRenderer,
                            "Cambia completamente la ruta de dibujo. REQUIERE reiniciar el core; no puede cambiarse realmente en caliente."
                        )
                        val pgxp = addToggle(
                            "PGXP — Corrección de geometría",
                            initialDiagnosticPGXP,
                            "Activa la corrección de precisión de polígonos. Solo funciona con renderizador por hardware."
                        )
                        val depth = addToggle(
                            "PGXP Depth Buffer",
                            initialDiagnosticPGXPDepthBuffer,
                            "Prueba la profundidad PGXP para descartar conflictos Z. Requiere PGXP activado y puede causar incompatibilidades."
                        )
                        val readbacks = addToggle(
                            "Renderizador Software para lecturas VRAM",
                            initialDiagnosticSoftwareReadbacks,
                            "Ejecuta una ruta software paralela para lecturas de VRAM y efectos de framebuffer. REQUIERE reiniciar el core."
                        )
                        val textureFilterNames = arrayOf(
                            "Nearest-Neighbor — sin suavizado",
                            "Bilinear — suavizado bilineal",
                            "Bilinear BinAlpha — sin mezcla de bordes",
                            "JINC2 — suavizado avanzado",
                            "JINC2 BinAlpha — avanzado sin mezcla de bordes",
                            "xBR — realce de contornos",
                            "xBR BinAlpha — contornos sin mezcla de bordes"
                        )
                        var selectedTextureFilter = initialDiagnosticTextureFilter.coerceIn(0, 6)
                        val textureFilterButton = Button(activity).apply {
                            text = "Filtro de texturas 3D: " + textureFilterNames[selectedTextureFilter]
                            textSize = 13f
                        }
                        root.addView(textureFilterButton)
                        addNote("SwanStation aplica este filtro a texturas de objetos 3D en el renderizador por hardware. El core fijado no expone un filtro 2D independiente.")
                        textureFilterButton.setOnClickListener {
                            AlertDialog.Builder(activity)
                                .setTitle("Filtro de texturas 3D")
                                .setSingleChoiceItems(textureFilterNames, selectedTextureFilter) { dialog, selected ->
                                    selectedTextureFilter = selected
                                    textureFilterButton.text = "Filtro de texturas 3D: " + textureFilterNames[selected]
                                    dialog.dismiss()
                                }
                                .setNegativeButton("Cancelar", null)
                                .show()
                        }

                        AlertDialog.Builder(activity)
                            .setTitle("Diagnóstico de gráficos")
                            .setView(scroll)
                            .setPositiveButton("Aplicar opciones") { _, _ ->
                                onDiagnosticGraphicsChanged(
                                    software.isChecked,
                                    pgxp.isChecked,
                                    depth.isChecked,
                                    readbacks.isChecked,
                                    selectedTextureFilter
                                )
                                onHideBars()
                            }
                            .setNegativeButton("Cancelar") { _, _ -> onHideBars() }
                            .show()
                    }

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
