
package com.tuempresa.ps1emu

import android.content.Context
import android.graphics.Color
import android.os.Build
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.os.VibrationEffect
import android.os.Vibrator
import android.os.VibratorManager
import android.view.Surface
import android.view.SurfaceHolder
import android.view.SurfaceView
import android.view.View
import android.widget.Button
import android.widget.LinearLayout
import android.widget.SeekBar
import android.widget.TextView
import androidx.appcompat.app.AppCompatActivity
import androidx.activity.OnBackPressedCallback
import android.app.AlertDialog
import android.widget.Toast
import androidx.core.view.WindowCompat
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.WindowInsetsControllerCompat
import java.io.File
import java.security.MessageDigest

class MainActivity : AppCompatActivity(), SurfaceHolder.Callback {

    companion object {
        init {
            System.loadLibrary("native-lib")
        }
    }

    external fun startEmulatorCore(
        surface: Surface,
        romPath: String,
        coreLibPath: String,
        saveDir: String,
        autoStatePath: String
    )

    external fun getCoreStatus(): String
    external fun setAnalogMode(enabled: Boolean)
    external fun getAnalogMode(): Boolean
    external fun setPS1ColorDepth(depth: Int)
    external fun setDiagnosticGraphicsOptions(softwareRenderer: Boolean, pgxp: Boolean, pgxpDepthBuffer: Boolean, softwareReadbacks: Boolean, textureFilter: Int)
    external fun setInternalResolutionScale(scale: Int)
    external fun setShaderFlags(flags: Int)
    external fun setAspectRatioMode(mode: Int)
    external fun setAudioEqBand(band: Int, gainDb: Float)
    external fun setAudioLimiterEnabled(enabled: Boolean)
    external fun sendKeyEvent(keyCode: Int, isPressed: Boolean)
    external fun sendTouchpadEvent(
        padId: Int,
        x: Float,
        y: Float,
        isTouching: Boolean
    )
    external fun sendScreenTouch(x: Float, y: Float, action: Int)
    external fun stopEmulatorCore(autoStatePath: String)
    external fun requestStateOperation(path: String, operation: Int): Boolean
    external fun requestGameReset(): Boolean

    private lateinit var loadingBox: LinearLayout
    private lateinit var txtOverlay: TextView
    private lateinit var gamepadView: GamepadOverlayView

    private var vibrateEnabled = false
    private var analogEnabled = true
    private var ps1ColorDepth = 0
    private var diagnosticSoftwareRenderer = false
    private var diagnosticPGXP = false
    private var diagnosticPGXPDepthBuffer = false
    private var diagnosticSoftwareReadbacks = false
    private var diagnosticTextureFilter = 0
    private var internalResolutionScale = 1
    private var shaderFlags = 0
    private var aspectRatioMode = 0
    private var audioEqGains = FloatArray(5) { 0f }
    private var audioLimiterEnabled = true

    private var biosPath = ""
    private var gamePath = ""

    private val uiHandler = Handler(Looper.getMainLooper())
    private val rehideRunnable = Runnable {
        hideSystemBars()
    }

    @Suppress("DEPRECATION")
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)

        val prefs = getSharedPreferences(
            "PS1EmuPrefs",
            Context.MODE_PRIVATE
        )

        vibrateEnabled = prefs.getBoolean("vibrate", false)

        // Migración única: iniciar el modo DualShock analógico apagado.
        // Después de esta primera ejecución, se conserva lo que el usuario elija.
        if (!prefs.getBoolean("ps1_analog_default_off_v1", false)) {
            prefs.edit()
                .putBoolean("ps1_analog", false)
                .putBoolean("ps1_analog_default_off_v1", true)
                .apply()
        }
        analogEnabled = prefs.getBoolean("ps1_analog", false)
        internalResolutionScale = prefs.getInt("ps1_internal_resolution_scale", if (prefs.getBoolean("ps1_enhanced_resolution_2x", false)) 2 else 1).coerceIn(1, 5)
        shaderFlags = prefs.getInt("ps1_shader_flags", if (prefs.getBoolean("ps1_fxaa", false)) 1 else 0)
        aspectRatioMode = prefs.getInt("ps1_aspect_ratio", 0).coerceIn(0, 2)
        audioEqGains = FloatArray(5) { index -> prefs.getFloat("ps1_audio_eq_$index", 0f).coerceIn(-12f, 12f) }
        audioLimiterEnabled = prefs.getBoolean("ps1_audio_limiter", true)
        diagnosticSoftwareRenderer = prefs.getBoolean("ps1_diag_software_renderer", false)
        diagnosticPGXP = prefs.getBoolean("ps1_diag_pgxp", false)
        diagnosticPGXPDepthBuffer = prefs.getBoolean("ps1_diag_pgxp_depth", false)
        diagnosticSoftwareReadbacks = prefs.getBoolean("ps1_diag_readbacks", false)
        diagnosticTextureFilter = prefs.getInt("ps1_diag_texture_filter", if (prefs.getBoolean("ps1_diag_alpha_filter", false)) 2 else 0).coerceIn(0, 6)

        // Configurar opciones antes de iniciar el core.
        setInternalResolutionScale(internalResolutionScale)
        setShaderFlags(shaderFlags)
        setAspectRatioMode(aspectRatioMode)
        audioEqGains.forEachIndexed { index, gain -> setAudioEqBand(index, gain) }
        setAudioLimiterEnabled(audioLimiterEnabled)
        setDiagnosticGraphicsOptions(diagnosticSoftwareRenderer, diagnosticPGXP, diagnosticPGXPDepthBuffer, diagnosticSoftwareReadbacks, diagnosticTextureFilter)

        InGameMenu.applyNotchMode(
            this,
            prefs.getBoolean("fullscreen_notch", true)
        )

        hideSystemBars()
        setContentView(R.layout.activity_main)

        loadingBox = findViewById(R.id.loading_box)
        txtOverlay = findViewById(R.id.txt_emu_overlay)
        gamepadView = findViewById(R.id.gamepad_overlay)

        gamepadView.xveeV2Enabled = (shaderFlags and 8192) != 0

        gamepadView.globalAlpha =
            prefs.getInt("opacity", 75) / 100f

        gamepadView.showAnalogs =
            prefs.getBoolean("show_touchpads", true)

        biosPath = intent.getStringExtra("BIOS_PATH") ?: ""
        gamePath = intent.getStringExtra("GAME_PATH") ?: ""

        // Perfil de compatibilidad para Chrono Cross: BilinearBinAlpha elimina los
        // bordes alfa cuadrados de las sombras según la prueba confirmada por el usuario.
        // Solo se aplica automáticamente si nunca eligió un filtro manualmente.
        if (isChronoCrossGame(gamePath) &&
            !prefs.contains("ps1_diag_texture_filter") &&
            !prefs.getBoolean("ps1_diag_alpha_filter", false)) {
            diagnosticTextureFilter = 2 // BilinearBinAlpha
            setDiagnosticGraphicsOptions(
                diagnosticSoftwareRenderer,
                diagnosticPGXP,
                diagnosticPGXPDepthBuffer,
                diagnosticSoftwareReadbacks,
                diagnosticTextureFilter
            )
        }

        // La preferencia de color pertenece a este juego. Cada título nuevo
        // empieza en OFF (predeterminado de SwanStation) si no tiene elección.
        val colorPrefs = getSharedPreferences("PS1EmuPrefs", Context.MODE_PRIVATE)
        ps1ColorDepth = colorPrefs.getInt(colorPreferenceKey(gamePath), 0)
            .let { if (it == 0 || it == 16 || it == 24 || it == 32) it else 0 }
        setPS1ColorDepth(ps1ColorDepth)

        findViewById<SurfaceView>(
            R.id.emulator_screen
        ).holder.addCallback(this)

        setupGamepadCallbacks()

        onBackPressedDispatcher.addCallback(this, object : OnBackPressedCallback(true) {
            override fun handleOnBackPressed() {
                AlertDialog.Builder(this@MainActivity)
                    .setTitle("Salir del juego")
                    .setMessage("¿Quieres salir del juego y volver al menú principal?")
                    .setPositiveButton("Sí") { _, _ -> finish() }
                    .setNegativeButton("No") { dialog, _ ->
                        dialog.dismiss()
                        hideSystemBars()
                    }
                    .setOnCancelListener { hideSystemBars() }
                    .show()
            }
        })

        window.decorView.setOnSystemUiVisibilityChangeListener { vis ->
            if ((vis and View.SYSTEM_UI_FLAG_FULLSCREEN) == 0) {
                uiHandler.removeCallbacks(rehideRunnable)
                uiHandler.postDelayed(rehideRunnable, 1000)
            }
        }
    }

    override fun onWindowFocusChanged(hasFocus: Boolean) {
        super.onWindowFocusChanged(hasFocus)

        if (hasFocus) {
            hideSystemBars()
        }
    }

    private fun setupGamepadCallbacks() {
        val editPanel = findViewById<LinearLayout>(R.id.edit_panel)
        val txtScale = findViewById<TextView>(R.id.txt_live_scale)
        val seekScale = findViewById<SeekBar>(R.id.seek_live_scale)

        gamepadView.onMenuButtonClick = {
            InGameMenu.show(
                this,
                gamepadView,
                initialAnalogMode = getAnalogMode(),

                onAnalogChanged = { requested ->
                    setAnalogMode(requested)
                    analogEnabled = getAnalogMode()
                    analogEnabled
                },

                onVibrateChanged = {
                    vibrateEnabled = it
                },

                initialColorDepth = ps1ColorDepth,
                initialDiagnosticSoftwareRenderer = diagnosticSoftwareRenderer,
                initialDiagnosticPGXP = diagnosticPGXP,
                initialDiagnosticPGXPDepthBuffer = diagnosticPGXPDepthBuffer,
                initialDiagnosticSoftwareReadbacks = diagnosticSoftwareReadbacks,
                initialDiagnosticTextureFilter = diagnosticTextureFilter,
                onDiagnosticGraphicsChanged = { software, pgxp, depth, readbacks, textureFilter ->
                    val rendererNeedsRestart = software != diagnosticSoftwareRenderer
                    val readbacksNeedRestart = readbacks != diagnosticSoftwareReadbacks
                    diagnosticSoftwareRenderer = software
                    diagnosticPGXP = pgxp
                    diagnosticPGXPDepthBuffer = depth
                    diagnosticSoftwareReadbacks = readbacks
                    diagnosticTextureFilter = textureFilter.coerceIn(0, 6)
                    getSharedPreferences("PS1EmuPrefs", Context.MODE_PRIVATE).edit()
                        .putBoolean("ps1_diag_software_renderer", software)
                        .putBoolean("ps1_diag_pgxp", pgxp)
                        .putBoolean("ps1_diag_pgxp_depth", depth)
                        .putBoolean("ps1_diag_readbacks", readbacks)
                        .putInt("ps1_diag_texture_filter", diagnosticTextureFilter)
                        .apply()
                    setDiagnosticGraphicsOptions(software, pgxp, depth, readbacks, diagnosticTextureFilter)
                    if (rendererNeedsRestart || readbacksNeedRestart) {
                        AlertDialog.Builder(this)
                            .setTitle("Reinicio necesario")
                            .setMessage("El cambio de renderizador o de lecturas VRAM necesita recargar el core. ¿Reiniciar ahora para aplicar todas las opciones?")
                            .setPositiveButton("Reiniciar ahora") { _, _ ->
                                val accepted = requestGameReset()
                                Toast.makeText(this, if (accepted) "Aplicando opciones y reiniciando…" else "No se pudo solicitar el reinicio.", Toast.LENGTH_LONG).show()
                            }
                            .setNegativeButton("Después") { _, _ ->
                                Toast.makeText(this, "Opciones guardadas. El renderizador/readbacks se aplicarán al reiniciar el juego.", Toast.LENGTH_LONG).show()
                            }
                            .show()
                    } else {
                        Toast.makeText(this, "PGXP y filtro actualizados. Comprueba el resultado en el juego.", Toast.LENGTH_SHORT).show()
                    }
                },
                onColorDepthChanged = { depth ->
                    ps1ColorDepth = depth
                    setPS1ColorDepth(depth)
                    getSharedPreferences("PS1EmuPrefs", Context.MODE_PRIVATE)
                        .edit().putInt(colorPreferenceKey(gamePath), depth).apply()
                },

                initialInternalResolutionScale = internalResolutionScale,
                initialShaderFlags = shaderFlags,
                initialAspectRatio = aspectRatioMode,
                initialAudioEqGains = audioEqGains.copyOf(),
                initialLimiterEnabled = audioLimiterEnabled,
                onAudioEqChanged = { band, gain ->
                    audioEqGains[band] = gain
                    setAudioEqBand(band, gain)
                    getSharedPreferences("PS1EmuPrefs", Context.MODE_PRIVATE).edit()
                        .putFloat("ps1_audio_eq_$band", gain).apply()
                },
                onLimiterChanged = { enabled ->
                    audioLimiterEnabled = enabled
                    setAudioLimiterEnabled(enabled)
                    getSharedPreferences("PS1EmuPrefs", Context.MODE_PRIVATE).edit()
                        .putBoolean("ps1_audio_limiter", enabled).apply()
                },
                onAspectRatioChanged = { mode ->
                    aspectRatioMode = mode.coerceIn(0, 2)
                    getSharedPreferences("PS1EmuPrefs", Context.MODE_PRIVATE)
                        .edit().putInt("ps1_aspect_ratio", aspectRatioMode).apply()
                    setAspectRatioMode(aspectRatioMode)
                },
                onShaderFlagsChanged = {
                    shaderFlags = it
                    setShaderFlags(it)
                },
                onInternalResolutionScaleChanged = { scale ->
                    internalResolutionScale = scale.coerceIn(1, 5)
                    getSharedPreferences("PS1EmuPrefs", Context.MODE_PRIVATE)
                        .edit()
                        .putInt("ps1_internal_resolution_scale", internalResolutionScale)
                        .apply()
                    setInternalResolutionScale(internalResolutionScale)
                },

                onQuickSave = { requestQuickState(1) },
                onQuickLoad = { requestQuickState(2) },
                onRestartGame = { confirmRestartGame() },
                onHideBars = {
                    hideSystemBars()
                }
            )
        }

        gamepadView.onXveeToggle = { enabled ->
            shaderFlags = if (enabled) shaderFlags or 8192 else shaderFlags and 8192.inv()
            getSharedPreferences("PS1EmuPrefs", Context.MODE_PRIVATE).edit()
                .putInt("ps1_shader_flags", shaderFlags)
                .putBoolean("ps1_fxaa", (shaderFlags and 1) != 0)
                .apply()
            setShaderFlags(shaderFlags)
            Toast.makeText(
                this,
                if (enabled) "XVEE Ligero V2 activado" else "XVEE Ligero V2 desactivado",
                Toast.LENGTH_SHORT
            ).show()
        }

        gamepadView.onButtonEvent = { id, pr ->
            if (pr) triggerHaptic()
            sendKeyEvent(id, pr)
        }

        gamepadView.onAnalogEvent = { id, nx, ny, act ->
            sendTouchpadEvent(id, nx, ny, act)

            if (id == 0 && !analogEnabled) {
                sendKeyEvent(6, act && nx < -0.4f)
                sendKeyEvent(7, act && nx > 0.4f)
                sendKeyEvent(4, act && ny < -0.4f)
                sendKeyEvent(5, act && ny > 0.4f)
            }
        }

        gamepadView.onEditToggle = { ed ->
            editPanel.visibility =
                if (ed) View.VISIBLE else View.GONE
        }

        gamepadView.onItemSelected = {
            val pct = (it.scale * 100).toInt()

            seekScale.progress =
                (pct - 60).coerceIn(0, 90)

            txtScale.text =
                "${it.id.label} | Tamaño: $pct%"
        }

        seekScale.setOnSeekBarChangeListener(
            object : SeekBar.OnSeekBarChangeListener {

                override fun onProgressChanged(
                    sb: SeekBar?,
                    p: Int,
                    u: Boolean
                ) {
                    if (!u) return

                    val it = gamepadView.selectedItem ?: return

                    it.scale = (60 + p) / 100f

                    txtScale.text =
                        "${it.id.label} | Tamaño: ${60 + p}%"

                    gamepadView.invalidate()
                }

                override fun onStartTrackingTouch(sb: SeekBar?) {}

                override fun onStopTrackingTouch(sb: SeekBar?) {}
            }
        )

        findViewById<Button>(R.id.btn_edit_accept).setOnClickListener {
            gamepadView.acceptEditMode()
        }
        findViewById<Button>(R.id.btn_edit_cancel).setOnClickListener {
            gamepadView.cancelEditMode()
        }
        findViewById<Button>(R.id.btn_edit_reset).setOnClickListener {
            gamepadView.resetEditModeToDefaults()
            gamepadView.selectedItem?.let { item ->
                seekScale.progress = ((item.scale * 100).toInt() - 60).coerceIn(0, 90)
                txtScale.text = "${item.id.label} | Tamaño: ${(item.scale * 100).toInt()}%"
            }
        }
    }

    private fun isChronoCrossGame(path: String): Boolean {
        val fileName = File(path).name.uppercase()
        val serials = arrayOf(
            "SLPM-87395", "SLPM-87396",
            "SLPS-02364", "SLPS-02365",
            "SLPS-02777", "SLPS-02778",
            "SLPS-91464", "SLPS-91465",
            "SLUS-01041", "SLUS-01080"
        )
        return fileName.contains("CHRONO CROSS") || serials.any { fileName.contains(it) }
    }

    private fun colorPreferenceKey(path: String): String {
        val identity = try { File(path).canonicalPath } catch (_: Exception) { path }
        val digest = MessageDigest.getInstance("SHA-256")
            .digest(identity.toByteArray(Charsets.UTF_8))
        val shortHash = digest.take(12).joinToString("") { "%02x".format(it.toInt() and 0xff) }
        return "ps1_color_mode_$shortHash"
    }

    private fun quickStateFile(): File {
        val folder = File(filesDir, "quick_states")
        if (!folder.exists()) folder.mkdirs()
        val baseName = File(gamePath).name
            .replace(Regex("[^A-Za-z0-9._-]"), "_")
            .ifBlank { "current_game" }
        val uniqueName = Integer.toHexString(gamePath.hashCode())
        return File(folder, "${baseName}_${uniqueName}.state")
    }

    private fun autoStateFile(): File {
        val folder = File(filesDir, "auto_states")
        if (!folder.exists()) folder.mkdirs()
        val baseName = File(gamePath).name
            .replace(Regex("[^A-Za-z0-9._-]"), "_")
            .ifBlank { "current_game" }
        val uniqueName = Integer.toHexString(gamePath.hashCode())
        return File(folder, "${baseName}_${uniqueName}.auto.state")
    }

    private fun requestQuickState(operation: Int) {
        val stateFile = quickStateFile()
        if (operation == 2 && !stateFile.exists()) {
            Toast.makeText(this, "Todavía no existe un guardado rápido para este juego.", Toast.LENGTH_LONG).show()
            return
        }
        val accepted = requestStateOperation(stateFile.absolutePath, operation)
        val message = if (!accepted) "El emulador todavía no está listo." else
            if (operation == 1) "Guardado rápido solicitado…" else "Carga rápida solicitada…"
        Toast.makeText(this, message, Toast.LENGTH_SHORT).show()
        if (accepted) {
            uiHandler.postDelayed({
                if (!isFinishing) {
                    val status = getCoreStatus()
                    if (status.contains("Estado") || status.contains("guardado") ||
                        status.contains("compatible") || status.contains("archivo")) {
                        Toast.makeText(this, status, Toast.LENGTH_LONG).show()
                    }
                }
            }, 500)
        }
        hideSystemBars()
    }

    private fun confirmRestartGame() {
        AlertDialog.Builder(this)
            .setTitle("Reiniciar juego")
            .setMessage("El juego volverá a comenzar desde el inicio. ¿Quieres continuar?")
            .setPositiveButton("Reiniciar") { _, _ ->
                val accepted = requestGameReset()
                Toast.makeText(
                    this,
                    if (accepted) "Reinicio solicitado…" else "El emulador todavía no está listo.",
                    Toast.LENGTH_SHORT
                ).show()
                if (accepted) {
                    uiHandler.postDelayed({
                        if (!isFinishing) {
                            val status = getCoreStatus()
                            if (status.contains("reiniciado") || status.contains("cargar el juego")) {
                                Toast.makeText(this, status, Toast.LENGTH_LONG).show()
                            }
                        }
                    }, 500)
                }
                hideSystemBars()
            }
            .setNegativeButton("Cancelar") { _, _ -> hideSystemBars() }
            .show()
    }

    private fun triggerHaptic() {
        if (!vibrateEnabled) return

        val vib =
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
                (getSystemService(
                    Context.VIBRATOR_MANAGER_SERVICE
                ) as VibratorManager).defaultVibrator
            } else {
                @Suppress("DEPRECATION")
                getSystemService(
                    Context.VIBRATOR_SERVICE
                ) as Vibrator
            }

        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            vib.vibrate(
                VibrationEffect.createOneShot(
                    20,
                    VibrationEffect.DEFAULT_AMPLITUDE
                )
            )
        } else {
            @Suppress("DEPRECATION")
            vib.vibrate(20)
        }
    }

    private fun hideSystemBars() {
        WindowCompat.setDecorFitsSystemWindows(
            window,
            false
        )

        val c = WindowInsetsControllerCompat(
            window,
            window.decorView
        )

        c.hide(WindowInsetsCompat.Type.systemBars())

        c.systemBarsBehavior =
            WindowInsetsControllerCompat.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
    }

    override fun surfaceCreated(holder: SurfaceHolder) {

        val core =
            "${applicationInfo.nativeLibraryDir}/libswanstation.so"

        if (gamePath.isEmpty() || !File(gamePath).exists()) {
            txtOverlay.setTextColor(Color.YELLOW)
            txtOverlay.text = "No se encontró el juego PS1."
            return
        }

        if (biosPath.isNotEmpty() && File(biosPath).exists()) {
            try {
                val b = File(biosPath).readBytes()

                File(filesDir, "scph1001.bin").writeBytes(b)
                File(filesDir, "scph5501.bin").writeBytes(b)

            } catch (_: Exception) {
            }
        }

        setAnalogMode(analogEnabled)
        setPS1ColorDepth(ps1ColorDepth)

        Thread(
            null,
            {
                val r = object : Runnable {
                    override fun run() {
                        val st = getCoreStatus()

                        if (st.startsWith("OK")) {
                            loadingBox.visibility = View.GONE

                        } else if (
                            st.startsWith("Rechazado") ||
                            st.startsWith("Error")
                        ) {
                            txtOverlay.setTextColor(
                                Color.parseColor("#FF6666")
                            )
                            txtOverlay.text = st

                        } else {
                            uiHandler.postDelayed(this, 100)
                        }
                    }
                }

                uiHandler.postDelayed(r, 100)

                val autoState = autoStateFile()
                startEmulatorCore(
                    holder.surface,
                    gamePath,
                    core,
                    filesDir.absolutePath,
                    autoState.absolutePath
                )
            },
            "EmuCoreThread",
            8 * 1024 * 1024
        ).start()
    }

    override fun surfaceChanged(
        holder: SurfaceHolder,
        format: Int,
        width: Int,
        height: Int
    ) {
    }

    override fun surfaceDestroyed(holder: SurfaceHolder) {
        stopEmulatorCore(autoStateFile().absolutePath)
    }
}
