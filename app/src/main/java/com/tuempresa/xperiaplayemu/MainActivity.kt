package com.tuempresa.xperiaplayemu

import android.annotation.SuppressLint
import android.content.Context
import android.os.Build
import android.os.Bundle
import android.os.VibrationEffect
import android.os.Vibrator
import android.os.VibratorManager
import android.view.KeyEvent
import android.view.MotionEvent
import android.view.Surface
import android.view.SurfaceHolder
import android.view.SurfaceView
import android.view.View
import android.widget.Button
import android.widget.Toast
import androidx.appcompat.app.AppCompatActivity
import androidx.core.view.WindowCompat
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.WindowInsetsControllerCompat

class MainActivity : AppCompatActivity(), SurfaceHolder.Callback {

    companion object {
        init { System.loadLibrary("native-lib") }
    }

    external fun startEmulatorCore(surface: Surface, romPath: String)
    external fun sendKeyEvent(keyCode: Int, isPressed: Boolean)
    external fun sendTouchpadEvent(padId: Int, x: Float, y: Float, isTouching: Boolean)
    external fun sendScreenTouch(x: Float, y: Float, action: Int)
    external fun stopEmulatorCore()

    private var vibrateEnabled = true
    private var buttonAlpha = 0.6f
    private var systemUri = ""
    private var gameUri = ""

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        hideSystemBars()
        setContentView(R.layout.activity_main)

        val prefs = getSharedPreferences("XperiaEmuPrefs", Context.MODE_PRIVATE)
        vibrateEnabled = prefs.getBoolean("vibrate", true)
        buttonAlpha = prefs.getInt("opacity", 60) / 100f
        val showTouchpads = prefs.getBoolean("show_touchpads", true)

        systemUri = intent.getStringExtra("SYSTEM_URI") ?: ""
        gameUri = intent.getStringExtra("GAME_URI") ?: ""

        val surfaceView = findViewById<SurfaceView>(R.id.emulator_screen)
        surfaceView.holder.addCallback(this)

        setupVirtualControls()
        setupTouchpads(showTouchpads)
        setupScreenTouch(surfaceView)

        val info = when {
            gameUri.isNotEmpty() -> "Iniciando con juego seleccionado..."
            systemUri.isNotEmpty() -> "Arrancando imagen Android 2.3..."
            else -> "Modo pantalla de prueba (sin ROM cargada)"
        }
        Toast.makeText(this, info, Toast.LENGTH_SHORT).show()
    }

    private fun triggerHaptic() {
        if (!vibrateEnabled) return
        val vibrator = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            val manager = getSystemService(Context.VIBRATOR_MANAGER_SERVICE) as VibratorManager
            manager.defaultVibrator
        } else {
            @Suppress("DEPRECATION")
            getSystemService(Context.VIBRATOR_SERVICE) as Vibrator
        }
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            vibrator.vibrate(VibrationEffect.createOneShot(25, VibrationEffect.DEFAULT_AMPLITUDE))
        } else {
            @Suppress("DEPRECATION")
            vibrator.vibrate(25)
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
            R.id.btn_up to KeyEvent.KEYCODE_DPAD_UP,
            R.id.btn_down to KeyEvent.KEYCODE_DPAD_DOWN,
            R.id.btn_left to KeyEvent.KEYCODE_DPAD_LEFT,
            R.id.btn_right to KeyEvent.KEYCODE_DPAD_RIGHT,
            R.id.btn_cross to KeyEvent.KEYCODE_BUTTON_A,
            R.id.btn_circle to KeyEvent.KEYCODE_BUTTON_B,
            R.id.btn_square to KeyEvent.KEYCODE_BUTTON_X,
            R.id.btn_triangle to KeyEvent.KEYCODE_BUTTON_Y,
            R.id.btn_l to KeyEvent.KEYCODE_BUTTON_L1,
            R.id.btn_r to KeyEvent.KEYCODE_BUTTON_R1,
            R.id.btn_select to KeyEvent.KEYCODE_BUTTON_SELECT,
            R.id.btn_start to KeyEvent.KEYCODE_BUTTON_START,
            R.id.btn_back to KeyEvent.KEYCODE_BACK,
            R.id.btn_home to KeyEvent.KEYCODE_HOME,
            R.id.btn_menu to KeyEvent.KEYCODE_MENU
        )
        for ((viewId, keyCode) in buttonMap) {
            val btn = findViewById<Button>(viewId)
            btn.alpha = buttonAlpha
            btn.setOnTouchListener { v, event ->
                when (event.action) {
                    MotionEvent.ACTION_DOWN -> {
                        v.alpha = (buttonAlpha + 0.35f).coerceAtMost(1.0f)
                        triggerHaptic()
                        sendKeyEvent(keyCode, true)
                    }
                    MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> {
                        v.alpha = buttonAlpha
                        sendKeyEvent(keyCode, false)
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

        if (!showTouchpads) {
            leftPad.visibility = View.GONE
            rightPad.visibility = View.GONE
            return
        }

        leftPad.alpha = (buttonAlpha * 0.7f).coerceAtLeast(0.15f)
        rightPad.alpha = (buttonAlpha * 0.7f).coerceAtLeast(0.15f)

        val padListener = { padId: Int ->
            View.OnTouchListener { view, event ->
                val normX = ((event.x / view.width) * 2f - 1f).coerceIn(-1f, 1f)
                val normY = ((event.y / view.height) * 2f - 1f).coerceIn(-1f, 1f)
                when (event.action) {
                    MotionEvent.ACTION_DOWN, MotionEvent.ACTION_MOVE -> {
                        view.alpha = (buttonAlpha + 0.25f).coerceAtMost(0.95f)
                        sendTouchpadEvent(padId, normX, normY, true)
                    }
                    MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> {
                        view.alpha = (buttonAlpha * 0.7f).coerceAtLeast(0.15f)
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
        val targetPath = when {
            systemUri.isNotEmpty() -> systemUri
            gameUri.isNotEmpty() -> gameUri
            else -> "${getExternalFilesDir(null)}/xperia_gingerbread.img"
        }
        Thread { startEmulatorCore(holder.surface, targetPath) }.start()
    }

    override fun surfaceChanged(holder: SurfaceHolder, format: Int, width: Int, height: Int) {}
    override fun surfaceDestroyed(holder: SurfaceHolder) { stopEmulatorCore() }
}

