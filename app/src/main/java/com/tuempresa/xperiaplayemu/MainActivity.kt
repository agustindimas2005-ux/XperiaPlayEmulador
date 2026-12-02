package com.tuempresa.xperiaplayemu

import android.annotation.SuppressLint
import android.content.Context
import android.graphics.Color
import android.os.Build
import android.os.Bundle
import android.os.VibrationEffect
import android.os.Vibrator
import android.os.VibratorManager
import android.view.MotionEvent
import android.view.Surface
import android.view.SurfaceHolder
import android.view.SurfaceView
import android.view.View
import android.widget.Button
import android.widget.LinearLayout
import android.widget.TextView
import androidx.appcompat.app.AppCompatActivity
import androidx.core.view.WindowCompat
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.WindowInsetsControllerCompat
import java.io.File

class MainActivity : AppCompatActivity(), SurfaceHolder.Callback {

    companion object { init { System.loadLibrary("native-lib") } }

    external fun startEmulatorCore(surface: Surface, romPath: String, coreLibPath: String, saveDir: String)
    external fun getCoreStatus(): String
    external fun sendKeyEvent(keyCode: Int, isPressed: Boolean)
    external fun sendTouchpadEvent(padId: Int, x: Float, y: Float, isTouching: Boolean)
    external fun sendScreenTouch(x: Float, y: Float, action: Int)
    external fun stopEmulatorCore()

    private lateinit var loadingBox: LinearLayout
    private lateinit var txtOverlay: TextView
    private lateinit var editor: ControlsEditor
    private var vibrateEnabled = false
    private var buttonAlpha = 0.75f
    private var showTouchpads = true
    private var biosPath = ""
    private var systemPath = ""
    private var gamePath = ""

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        hideSystemBars()
        setContentView(R.layout.activity_main)

        loadingBox = findViewById(R.id.loading_box)
        txtOverlay = findViewById(R.id.txt_emu_overlay)
        editor = ControlsEditor(this)
        editor.setup()

        val prefs = getSharedPreferences("XperiaEmuPrefs", Context.MODE_PRIVATE)
        vibrateEnabled = prefs.getBoolean("vibrate", false)
        buttonAlpha = prefs.getInt("opacity", 75) / 100f
        showTouchpads = prefs.getBoolean("show_touchpads", true)

        biosPath = intent.getStringExtra("BIOS_PATH") ?: ""
        systemPath = intent.getStringExtra("SYSTEM_PATH") ?: ""
        gamePath = intent.getStringExtra("GAME_PATH") ?: ""

        findViewById<SurfaceView>(R.id.emulator_screen).holder.addCallback(this)
        setupVirtualControls()
        setupTouchpads()
    }

    private fun triggerHaptic() {
        if (!vibrateEnabled) return
        val vib = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            (getSystemService(Context.VIBRATOR_MANAGER_SERVICE) as VibratorManager).defaultVibrator
        } else { @Suppress("DEPRECATION") getSystemService(Context.VIBRATOR_SERVICE) as Vibrator }
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) vib.vibrate(VibrationEffect.createOneShot(25, VibrationEffect.DEFAULT_AMPLITUDE))
        else { @Suppress("DEPRECATION") vib.vibrate(25) }
    }

    private fun hideSystemBars() {
        WindowCompat.setDecorFitsSystemWindows(window, false)
        val c = WindowInsetsControllerCompat(window, window.decorView)
        c.hide(WindowInsetsCompat.Type.systemBars())
        c.systemBarsBehavior = WindowInsetsControllerCompat.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
    }

    @SuppressLint("ClickableViewAccessibility")
    private fun setupVirtualControls() {
        val prefs = getSharedPreferences("XperiaEmuPrefs", Context.MODE_PRIVATE)
        val map = mapOf(
            R.id.btn_up to 4, R.id.btn_down to 5, R.id.btn_left to 6, R.id.btn_right to 7,
            R.id.btn_cross to 0, R.id.btn_circle to 8, R.id.btn_square to 1, R.id.btn_triangle to 9,
            R.id.btn_l to 10, R.id.btn_r to 11, R.id.btn_select to 2, R.id.btn_start to 3, R.id.btn_menu to 14
        )
        for ((viewId, retroId) in map) {
            val btn = findViewById<Button>(viewId)
            btn.alpha = buttonAlpha
            var dX = 0f; var dY = 0f
            btn.setOnTouchListener { v, ev ->
                if (editor.isEditMode && retroId != 14) {
                    val target = if (viewId == R.id.btn_select || viewId == R.id.btn_start) findViewById<View>(R.id.center_bar) else v
                    when (ev.action) {
                        MotionEvent.ACTION_DOWN -> { editor.selectControlForEdit(target); dX = target.x - ev.rawX; dY = target.y - ev.rawY }
                        MotionEvent.ACTION_MOVE -> { target.x = ev.rawX + dX; target.y = ev.rawY + dY }
                        MotionEvent.ACTION_UP -> prefs.edit().putFloat("pos_x_${target.id}", target.x).putFloat("pos_y_${target.id}", target.y).apply()
                    }
                    return@setOnTouchListener true
                }
                when (ev.action) {
                    MotionEvent.ACTION_DOWN -> {
                        v.alpha = (buttonAlpha + 0.25f).coerceAtMost(1.0f); triggerHaptic()
                        if (retroId == 14) editor.toggle { setupTouchpads() } else sendKeyEvent(retroId, true)
                    }
                    MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> { v.alpha = buttonAlpha; if (retroId != 14) sendKeyEvent(retroId, false) }
                }
                true
            }
        }
    }

    @SuppressLint("ClickableViewAccessibility")
    private fun setupTouchpads() {
        val prefs = getSharedPreferences("XperiaEmuPrefs", Context.MODE_PRIVATE)
        val pads = listOf(findViewById<AnalogStickView>(R.id.touchpad_left) to 0, findViewById<AnalogStickView>(R.id.touchpad_right) to 1)
        for ((pad, id) in pads) {
            if (!showTouchpads) { pad.visibility = View.GONE; continue }
            pad.alpha = buttonAlpha
            pad.onMoveListener = { nx, ny, active -> sendTouchpadEvent(id, nx, ny, active) }
            var dX = 0f; var dY = 0f
            pad.setOnTouchListener { v, ev ->
                if (editor.isEditMode) {
                    when (ev.action) {
                        MotionEvent.ACTION_DOWN -> { editor.selectControlForEdit(v); dX = v.x - ev.rawX; dY = v.y - ev.rawY }
                        MotionEvent.ACTION_MOVE -> { v.x = ev.rawX + dX; v.y = ev.rawY + dY }
                        MotionEvent.ACTION_UP -> prefs.edit().putFloat("pos_x_${v.id}", v.x).putFloat("pos_y_${v.id}", v.y).apply()
                    }
                    return@setOnTouchListener true
                }
                false // Deja que AnalogStickView maneje la palanca móvil
            }
        }
    }

    override fun surfaceCreated(holder: SurfaceHolder) {
        val targetGame = if (gamePath.isNotEmpty()) gamePath else systemPath
        val corePath = "${applicationInfo.nativeLibraryDir}/libpcsx_rearmed.so"
        if (targetGame.isEmpty() || !File(targetGame).exists()) {
            txtOverlay.setTextColor(Color.YELLOW); txtOverlay.text = "No se encontró el juego."; return
        }
        if (biosPath.isNotEmpty() && File(biosPath).exists()) {
            try {
                val b = File(biosPath).readBytes()
                File(filesDir, "scph1001.bin").writeBytes(b); File(filesDir, "scph5501.bin").writeBytes(b)
            } catch (_: Exception) {}
        }
        Thread(null, {
            // Revisar cada 150ms hasta que arranque (sin esperar 1.5s fijos)
            val handler = android.os.Handler(android.os.Looper.getMainLooper())
            val checkRunnable = object : Runnable {
                override fun run() {
                    val st = getCoreStatus()
                    if (st.startsWith("OK")) {
                        loadingBox.visibility = View.GONE
                    } else if (st.startsWith("Rechazado") || st.startsWith("Error")) {
                        txtOverlay.setTextColor(Color.parseColor("#FF6666")); txtOverlay.text = st
                    } else {
                        handler.postDelayed(this, 150)
                    }
                }
            }
            handler.postDelayed(checkRunnable, 150)
            startEmulatorCore(holder.surface, targetGame, corePath, filesDir.absolutePath)
        }, "EmuCoreThread", 8 * 1024 * 1024).start()
    }

    override fun surfaceChanged(holder: SurfaceHolder, format: Int, width: Int, height: Int) {}
    override fun surfaceDestroyed(holder: SurfaceHolder) { stopEmulatorCore() }
}
