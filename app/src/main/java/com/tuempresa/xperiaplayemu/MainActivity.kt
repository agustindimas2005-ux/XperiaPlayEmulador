package com.tuempresa.xperiaplayemu

import android.annotation.SuppressLint
import android.content.Context
import android.graphics.Color
import android.net.Uri
import android.os.Build
import android.os.Bundle
import android.os.VibrationEffect
import android.os.Vibrator
import android.os.VibratorManager
import android.provider.OpenableColumns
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
import java.io.FileOutputStream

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
    private var buttonAlpha = 0.6f
    private var biosUri = ""
    private var systemUri = ""
    private var gameUri = ""

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        hideSystemBars()
        setContentView(R.layout.activity_main)

        txtOverlay = findViewById(R.id.txt_emu_overlay)
        val prefs = getSharedPreferences("XperiaEmuPrefs", Context.MODE_PRIVATE)
        vibrateEnabled = prefs.getBoolean("vibrate", true)
        buttonAlpha = prefs.getInt("opacity", 60) / 100f
        val showTouchpads = prefs.getBoolean("show_touchpads", true)

        biosUri = intent.getStringExtra("BIOS_URI") ?: ""
        systemUri = intent.getStringExtra("SYSTEM_URI") ?: ""
        gameUri = intent.getStringExtra("GAME_URI") ?: ""

        val surfaceView = findViewById<SurfaceView>(R.id.emulator_screen)
        surfaceView.holder.addCallback(this)

        setupVirtualControls()
        setupTouchpads(showTouchpads)
        setupScreenTouch(surfaceView)
    }

    private fun getFileName(uri: Uri): String {
        var name = "game.bin"
        contentResolver.query(uri, null, null, null, null)?.use { cursor ->
            if (cursor.moveToFirst()) {
                val idx = cursor.getColumnIndex(OpenableColumns.DISPLAY_NAME)
                if (idx >= 0) name = cursor.getString(idx)
            }
        }
        return name
    }

    private fun copyUriToFile(uriString: String, targetName: String): String {
        if (uriString.isEmpty()) return ""
        return try {
            val uri = Uri.parse(uriString)
            val destFile = File(filesDir, targetName)
            contentResolver.openInputStream(uri)?.use { input ->
                FileOutputStream(destFile).use { output ->
                    input.copyTo(output)
                }
            }
            destFile.absolutePath
        } catch (e: Exception) {
            e.printStackTrace()
            ""
        }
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
            R.id.btn_up to 4, R.id.btn_down to 5, R.id.btn_left to 6, R.id.btn_right to 7,
            R.id.btn_cross to 0, R.id.btn_circle to 8, R.id.btn_square to 1, R.id.btn_triangle to 9,
            R.id.btn_l to 10, R.id.btn_r to 11, R.id.btn_select to 2, R.id.btn_start to 3,
            R.id.btn_back to 12, R.id.btn_home to 13, R.id.btn_menu to 14
        )
        for ((viewId, retroId) in buttonMap) {
            val btn = findViewById<Button>(viewId)
            btn.alpha = buttonAlpha
            btn.setOnTouchListener { v, event ->
                when (event.action) {
                    MotionEvent.ACTION_DOWN -> {
                        v.alpha = (buttonAlpha + 0.35f).coerceAtMost(1.0f)
                        triggerHaptic()
                        when (retroId) {
                            12, 13 -> { stopEmulatorCore(); finish() }
                            14 -> Toast.makeText(this, getCoreStatus(), Toast.LENGTH_LONG).show()
                            else -> sendKeyEvent(retroId, true)
                        }
                    }
                    MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> {
                        v.alpha = buttonAlpha
                        if (retroId < 12) sendKeyEvent(retroId, false)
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
        val selectedUri = if (gameUri.isNotEmpty()) gameUri else systemUri
        val corePath = "${applicationInfo.nativeLibraryDir}/libpcsx_rearmed.so"
        val savePath = filesDir.absolutePath

        if (selectedUri.isEmpty()) {
            txtOverlay.setTextColor(Color.YELLOW)
            txtOverlay.text = "No cargaste ningún juego.\nPulsa BACK para volver al menú."
            return
        }

        Thread {
            runOnUiThread {
                txtOverlay.setTextColor(Color.CYAN)
                txtOverlay.text = "Copiando archivos del juego y BIOS...\nEspera unos segundos."
            }

            if (biosUri.isNotEmpty()) {
                copyUriToFile(biosUri, "scph1001.bin")
                copyUriToFile(biosUri, "scph5501.bin")
            }

            val romName = getFileName(Uri.parse(selectedUri))
            filesDir.listFiles()?.forEach {
                if (it.isFile && it.name != "scph1001.bin" && it.name != "scph5501.bin" && it.name != romName) {
                    it.delete()
                }
            }
            val realRomPath = copyUriToFile(selectedUri, romName)

            android.os.Handler(android.os.Looper.getMainLooper()).postDelayed({
                val status = getCoreStatus()
                if (status.startsWith("OK")) {
                    txtOverlay.visibility = View.GONE
                } else {
                    txtOverlay.setTextColor(Color.parseColor("#FF6666"))
                    txtOverlay.text = "No se pudo iniciar el juego:\n$status\n\nPulsa BACK para volver."
                }
            }, 1500)

            startEmulatorCore(holder.surface, realRomPath, corePath, savePath)
        }.start()
    }

    override fun surfaceChanged(holder: SurfaceHolder, format: Int, width: Int, height: Int) {}
    override fun surfaceDestroyed(holder: SurfaceHolder) { stopEmulatorCore() }
}
