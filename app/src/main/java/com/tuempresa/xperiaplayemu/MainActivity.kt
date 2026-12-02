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
import android.widget.TextView
import android.widget.Toast
import androidx.appcompat.app.AppCompatActivity
import androidx.core.view.WindowCompat
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.WindowInsetsControllerCompat
import java.io.File

class MainActivity : AppCompatActivity(), SurfaceHolder.Callback {

    companion object {
        init { System.loadLibrary("native-lib") }
    }

    external fun startEmulatorCore(surface: Surface, romPath: String, coreLibPath: String, saveDir: String)
    external fun getCoreStatus(): String
    external fun sendKeyEvent(keyCode: Int, isPressed: Boolean)
    external fun sendTouchpadEvent(padId: Int, x: Float, y: Float, isTouching: Boolean)
    external fun sendScreenTouch(x: Float, y: Float, action: Int)
    external fun stopEmulatorCore()

    private lateinit var txtOverlay: TextView
    private var vibrateEnabled = true
    private var buttonAlpha = 0.75f
    private var isEditMode = false
    private var biosPath = ""
    private var systemPath = ""
    private var gamePath = ""

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        hideSystemBars()
        setContentView(R.layout.activity_main)

        txtOverlay = findViewById(R.id.txt_emu_overlay)
        val prefs = getSharedPreferences("XperiaEmuPrefs", Context.MODE_PRIVATE)
        vibrateEnabled = prefs.getBoolean("vibrate", true)
        buttonAlpha = prefs.getInt("opacity", 75) / 100f
        val scaleFactor = 0.7f + (prefs.getInt("btn_scale", 30) / 100f)
        val showTouchpads = prefs.getBoolean("show_touchpads", true)

        biosPath = intent.getStringExtra("BIOS_PATH") ?: ""
        systemPath = intent.getStringExtra("SYSTEM_PATH") ?: ""
        gamePath = intent.getStringExtra("GAME_PATH") ?: ""

        val surfaceView = findViewById<SurfaceView>(R.id.emulator_screen)
        surfaceView.holder.addCallback(this)

        applyScaleAndPositions(scaleFactor)
        setupVirtualControls()
        setupTouchpads(showTouchpads)
        setupScreenTouch(surfaceView)
    }

    @SuppressLint("ClickableViewAccessibility")
    private fun applyScaleAndPositions(scale: Float) {
        val prefs = getSharedPreferences("XperiaEmuPrefs", Context.MODE_PRIVATE)
        val movableGroups = listOf(
            findViewById<View>(R.id.dpad_container),
            findViewById<View>(R.id.action_container),
            findViewById<View>(R.id.touchpads_container),
            findViewById<View>(R.id.btn_l),
            findViewById<View>(R.id.btn_r)
        )

        for (v in movableGroups) {
            v.scaleX = scale
            v.scaleY = scale
            val savedX = prefs.getFloat("pos_x_${v.id}", Float.NaN)
            val savedY = prefs.getFloat("pos_y_${v.id}", Float.NaN)
            if (!savedX.isNaN() && !savedY.isNaN()) {
                v.x = savedX
                v.y = savedY
            }
        }
    }

    @SuppressLint("ClickableViewAccessibility")
    private fun enableDragForGroup(group: View, enable: Boolean) {
        if (!enable) {
            group.setOnTouchListener(null)
            return
        }
        var dX = 0f
        var dY = 0f
        group.setOnTouchListener { v, event ->
            when (event.action) {
                MotionEvent.ACTION_DOWN -> {
                    dX = v.x - event.rawX
                    dY = v.y - event.rawY
                }
                MotionEvent.ACTION_MOVE -> {
                    v.x = event.rawX + dX
                    v.y = event.rawY + dY
                }
                MotionEvent.ACTION_UP -> {
                    getSharedPreferences("XperiaEmuPrefs", Context.MODE_PRIVATE).edit()
                        .putFloat("pos_x_${v.id}", v.x)
                        .putFloat("pos_y_${v.id}", v.y)
                        .apply()
                }
            }
            true
        }
    }

    private fun toggleEditMode() {
        isEditMode = !isEditMode
        val btnMenu = findViewById<Button>(R.id.btn_menu)
        val groups = listOf(
            findViewById<View>(R.id.dpad_container),
            findViewById<View>(R.id.action_container),
            findViewById<View>(R.id.touchpads_container)
        )
        for (g in groups) enableDragForGroup(g, isEditMode)

        if (isEditMode) {
            btnMenu.text = "GUARDAR"
            btnMenu.setTextColor(Color.YELLOW)
            Toast.makeText(this, "Modo Mover: Arrastra la cruceta, botones o touchpads", Toast.LENGTH_LONG).show()
        } else {
            btnMenu.text = "MOVER"
            btnMenu.setTextColor(Color.parseColor("#00CCFF"))
            Toast.makeText(this, "Posiciones guardadas ✓", Toast.LENGTH_SHORT).show()
        }
    }

    private fun triggerHaptic() {
        if (!vibrateEnabled) return
        val vibrator = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            (getSystemService(Context.VIBRATOR_MANAGER_SERVICE) as VibratorManager).defaultVibrator
        } else {
            @Suppress("DEPRECATION") getSystemService(Context.VIBRATOR_SERVICE) as Vibrator
        }
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            vibrator.vibrate(VibrationEffect.createOneShot(25, VibrationEffect.DEFAULT_AMPLITUDE))
        } else {
            @Suppress("DEPRECATION") vibrator.vibrate(25)
        }
    }

    private fun hideSystemBars() {
        WindowCompat.setDecorFitsSystemWindows(window, false)
        val controller = WindowInsetsControllerCompat(window, window.decorView)
        controller.hide(WindowInsetsCompat.Type.systemBars())
        controller.systemBarsBehavior = WindowInsetsControllerCompat.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
    }

    @SuppressLint("ClickableViewAccessibility")
    private fun setupVirtualControls() {
        val buttonMap = mapOf(
            R.id.btn_up to 4, R.id.btn_down to 5, R.id.btn_left to 6, R.id.btn_right to 7,
            R.id.btn_cross to 0, R.id.btn_circle to 8, R.id.btn_square to 1, R.id.btn_triangle to 9,
            R.id.btn_l to 10, R.id.btn_r to 11, R.id.btn_select to 2, R.id.btn_start to 3,
            R.id.btn_back to 12, R.id.btn_home to 13, R.id.btn_menu to 14
        )
        for ((viewId, retroId) in buttonMap) {
            val btn = findViewById<Button>(viewId)
            btn.alpha = buttonAlpha
            btn.setOnTouchListener { v, event ->
                if (isEditMode && (viewId == R.id.btn_l || viewId == R.id.btn_r)) {
                    // Permitir arrastrar L y R directamente en modo mover
                    when (event.action) {
                        MotionEvent.ACTION_MOVE -> { v.x = event.rawX - v.width / 2f; v.y = event.rawY - v.height / 2f }
                        MotionEvent.ACTION_UP -> getSharedPreferences("XperiaEmuPrefs", Context.MODE_PRIVATE).edit()
                            .putFloat("pos_x_${v.id}", v.x).putFloat("pos_y_${v.id}", v.y).apply()
                    }
                    return@setOnTouchListener true
                }
                when (event.action) {
                    MotionEvent.ACTION_DOWN -> {
                        v.alpha = (buttonAlpha + 0.25f).coerceAtMost(1.0f)
                        triggerHaptic()
                        when (retroId) {
                            12, 13 -> { stopEmulatorCore(); finish() }
                            14 -> toggleEditMode()
                            else -> if (!isEditMode) sendKeyEvent(retroId, true)
                        }
                    }
                    MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> {
                        v.alpha = buttonAlpha
                        if (retroId < 12 && !isEditMode) sendKeyEvent(retroId, false)
                    }
                }
                true
            }
        }
    }

    @SuppressLint("ClickableViewAccessibility")
    private fun setupTouchpads(showTouchpads: Boolean) {
        val leftPad = findViewById<View>(R.id.touchpad_left)
        val rightPad = findViewById<View>(R.id.touchpad_right)
        if (!showTouchpads) { leftPad.visibility = View.GONE; rightPad.visibility = View.GONE; return }

        leftPad.alpha = buttonAlpha
        rightPad.alpha = buttonAlpha
        val padListener = { padId: Int ->
            View.OnTouchListener { view, event ->
                if (isEditMode) return@OnTouchListener false
                val normX = ((event.x / view.width) * 2f - 1f).coerceIn(-1f, 1f)
                val normY = ((event.y / view.height) * 2f - 1f).coerceIn(-1f, 1f)
                when (event.action) {
                    MotionEvent.ACTION_DOWN, MotionEvent.ACTION_MOVE -> {
                        view.alpha = (buttonAlpha + 0.2f).coerceAtMost(1.0f)
                        sendTouchpadEvent(padId, normX, normY, true)
                    }
                    MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> {
                        view.alpha = buttonAlpha
                        sendTouchpadEvent(padId, 0f, 0f, false)
                    }
                }
                true
            }
        }
        leftPad.setOnTouchListener(padListener(0))
        rightPad.setOnTouchListener(padListener(1))
    }

    @SuppressLint("ClickableViewAccessibility")
    private fun setupScreenTouch(surfaceView: SurfaceView) {
        surfaceView.setOnTouchListener { view, event ->
            val scaledX = (event.x / view.width) * 854f
            val scaledY = (event.y / view.height) * 480f
            sendScreenTouch(scaledX, scaledY, event.actionMasked)
true
}
}
override fun surfaceCreated(holder: SurfaceHolder) {
val targetGamePath = if (gamePath.isNotEmpty()) gamePath else systemPath
val corePath = "${applicationInfo.nativeLibraryDir}/libpcsx_rearmed.so"
val savePath = filesDir.absolutePath
if (targetGamePath.isEmpty() || !File(targetGamePath).exists()) {
txtOverlay.setTextColor(Color.YELLOW)
txtOverlay.text = "No se encontró el archivo del juego.\n\nPulsa BACK para volver."
return
}
if (biosPath.isNotEmpty() && File(biosPath).exists()) {
try {
val biosBytes = File(biosPath).readBytes()
File(filesDir, "scph1001.bin").writeBytes(biosBytes)
File(filesDir, "scph5501.bin").writeBytes(biosBytes)
} catch (_: Exception) {}
}
txtOverlay.setTextColor(Color.CYAN)
txtOverlay.text = "Iniciando motor con audio..."
val emuThread = Thread(null, {
android.os.Handler(android.os.Looper.getMainLooper()).postDelayed({
val status = getCoreStatus()
if (status.startsWith("OK")) {
txtOverlay.visibility = View.GONE
} else {
txtOverlay.setTextColor(Color.parseColor("#FF6666"))
txtOverlay.text = "Aviso del motor:\n$status\n\nPulsa BACK para volver."
}
}, 1200)
startEmulatorCore(holder.surface, targetGamePath, corePath, savePath)
}, "EmuCoreThread", 8 * 1024 * 1024)
emuThread.start()
}
override fun surfaceChanged(holder: SurfaceHolder, format: Int, width: Int, height: Int) {}
override fun surfaceDestroyed(holder: SurfaceHolder) { stopEmulatorCore() }
}
