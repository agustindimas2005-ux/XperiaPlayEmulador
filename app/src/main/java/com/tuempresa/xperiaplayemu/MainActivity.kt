package com.tuempresa.xperiaplayemu

import android.content.Context
import android.graphics.Color
import android.os.Build
import android.os.Bundle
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
    private lateinit var gamepadView: GamepadOverlayView
    private var vibrateEnabled = false
    private var biosPath = ""
    private var systemPath = ""
    private var gamePath = ""

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        hideSystemBars()
        setContentView(R.layout.activity_main)

        loadingBox = findViewById(R.id.loading_box)
        txtOverlay = findViewById(R.id.txt_emu_overlay)
        gamepadView = findViewById(R.id.gamepad_overlay)

        val prefs = getSharedPreferences("XperiaEmuPrefs", Context.MODE_PRIVATE)
        vibrateEnabled = prefs.getBoolean("vibrate", false)
        gamepadView.globalAlpha = prefs.getInt("opacity", 75) / 100f
        gamepadView.showAnalogs = prefs.getBoolean("show_touchpads", true)

        biosPath = intent.getStringExtra("BIOS_PATH") ?: ""
        systemPath = intent.getStringExtra("SYSTEM_PATH") ?: ""
        gamePath = intent.getStringExtra("GAME_PATH") ?: ""

        findViewById<SurfaceView>(R.id.emulator_screen).holder.addCallback(this)
        setupGamepadCallbacks()
    }

    private fun setupGamepadCallbacks() {
        val editPanel = findViewById<LinearLayout>(R.id.edit_panel)
        val txtScale = findViewById<TextView>(R.id.txt_live_scale)
        val seekScale = findViewById<SeekBar>(R.id.seek_live_scale)

        gamepadView.onButtonEvent = { retroId, pressed ->
            if (pressed) triggerHaptic()
            sendKeyEvent(retroId, pressed)
        }
        gamepadView.onAnalogEvent = { padId, nx, ny, active ->
            sendTouchpadEvent(padId, nx, ny, active)
        }
        gamepadView.onEditToggle = { editing ->
            editPanel.visibility = if (editing) View.VISIBLE else View.GONE
        }
        gamepadView.onItemSelected = { item ->
            val pct = (item.scale * 100).toInt()
            seekScale.progress = (pct - 60).coerceIn(0, 90)
            txtScale.text = "${item.id.label} | Tamaño: $pct%"
        }

        seekScale.setOnSeekBarChangeListener(object : SeekBar.OnSeekBarChangeListener {
            override fun onProgressChanged(sb: SeekBar?, progress: Int, fromUser: Boolean) {
                if (!fromUser) return
                val item = gamepadView.selectedItem ?: return
                val pct = 60 + progress
                item.scale = pct / 100f
                txtScale.text = "${item.id.label} | Tamaño: $pct%"
                gamepadView.saveLayout()
                gamepadView.invalidate()
            }
            override fun onStartTrackingTouch(sb: SeekBar?) {}
            override fun onStopTrackingTouch(sb: SeekBar?) {}
        })

        findViewById<Button>(R.id.btn_reset_layout).setOnClickListener {
            gamepadView.resetToDefaultPositions(loadSaved = false)
            gamepadView.saveLayout()
        }
    }

    private fun triggerHaptic() {
        if (!vibrateEnabled) return
        val vib = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            (getSystemService(Context.VIBRATOR_MANAGER_SERVICE) as VibratorManager).defaultVibrator
        } else { @Suppress("DEPRECATION") getSystemService(Context.VIBRATOR_SERVICE) as Vibrator }
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) vib.vibrate(VibrationEffect.createOneShot(20, VibrationEffect.DEFAULT_AMPLITUDE))
        else { @Suppress("DEPRECATION") vib.vibrate(20) }
    }

    private fun hideSystemBars() {
        WindowCompat.setDecorFitsSystemWindows(window, false)
        val c = WindowInsetsControllerCompat(window, window.decorView)
        c.hide(WindowInsetsCompat.Type.systemBars())
        c.systemBarsBehavior = WindowInsetsControllerCompat.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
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
            val handler = android.os.Handler(android.os.Looper.getMainLooper())
            val checkRunnable = object : Runnable {
                override fun run() {
                    val st = getCoreStatus()
                    if (st.startsWith("OK")) loadingBox.visibility = View.GONE
                    else if (st.startsWith("Rechazado") || st.startsWith("Error")) {
                        txtOverlay.setTextColor(Color.parseColor("#FF6666")); txtOverlay.text = st
                    } else handler.postDelayed(this, 100)
                }
            }
            handler.postDelayed(checkRunnable, 100)
            startEmulatorCore(holder.surface, targetGame, corePath, filesDir.absolutePath)
        }, "EmuCoreThread", 8 * 1024 * 1024).start()
    }

    override fun surfaceChanged(holder: SurfaceHolder, format: Int, width: Int, height: Int) {}
    override fun surfaceDestroyed(holder: SurfaceHolder) { stopEmulatorCore() }
}
