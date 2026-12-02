package com.tuempresa.xperiaplayemu

import android.app.AlertDialog
import android.content.Context
import android.content.Intent
import android.net.Uri
import android.os.Bundle
import android.widget.Button
import android.widget.CheckBox
import android.widget.SeekBar
import android.widget.TextView
import androidx.activity.result.contract.ActivityResultContracts
import androidx.appcompat.app.AppCompatActivity
import androidx.core.view.WindowCompat
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.WindowInsetsControllerCompat

class LauncherActivity : AppCompatActivity() {

    private lateinit var txtStatus: TextView
    private var selectedBiosUri: String = ""
    private var selectedSystemUri: String = ""
    private var selectedGameUri: String = ""

    private val pickBiosLauncher = registerForActivityResult(ActivityResultContracts.OpenDocument()) { uri: Uri? ->
        uri?.let {
            contentResolver.takePersistableUriPermission(it, Intent.FLAG_GRANT_READ_URI_PERMISSION)
            selectedBiosUri = it.toString()
            updateStatusText()
        }
    }

    private val pickSystemLauncher = registerForActivityResult(ActivityResultContracts.OpenDocument()) { uri: Uri? ->
        uri?.let {
            contentResolver.takePersistableUriPermission(it, Intent.FLAG_GRANT_READ_URI_PERMISSION)
            selectedSystemUri = it.toString()
            updateStatusText()
        }
    }

    private val pickGameLauncher = registerForActivityResult(ActivityResultContracts.OpenDocument()) { uri: Uri? ->
        uri?.let {
            contentResolver.takePersistableUriPermission(it, Intent.FLAG_GRANT_READ_URI_PERMISSION)
            selectedGameUri = it.toString()
            updateStatusText()
        }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        hideSystemBars()
        setContentView(R.layout.activity_launcher)

        val prefs = getSharedPreferences("XperiaEmuPrefs", Context.MODE_PRIVATE)
        txtStatus = findViewById(R.id.txt_status)

        val chkVibrate = findViewById<CheckBox>(R.id.chk_vibrate)
        val chkTouchpads = findViewById<CheckBox>(R.id.chk_touchpads)
        val seekOpacity = findViewById<SeekBar>(R.id.seek_opacity)

        chkVibrate.isChecked = prefs.getBoolean("vibrate", true)
        chkTouchpads.isChecked = prefs.getBoolean("show_touchpads", true)
        seekOpacity.progress = prefs.getInt("opacity", 60)
        selectedBiosUri = prefs.getString("bios_uri", "") ?: ""
        selectedSystemUri = prefs.getString("system_uri", "") ?: ""
        selectedGameUri = prefs.getString("game_uri", "") ?: ""
        updateStatusText()

        findViewById<Button>(R.id.btn_select_bios).setOnClickListener {
            pickBiosLauncher.launch(arrayOf("*/*"))
        }

        findViewById<Button>(R.id.btn_select_game).setOnClickListener {
            pickGameLauncher.launch(arrayOf("*/*"))
        }

        findViewById<Button>(R.id.btn_select_system).setOnClickListener {
            pickSystemLauncher.launch(arrayOf("*/*"))
        }

        findViewById<Button>(R.id.btn_developer).setOnClickListener {
            // Agustin Dimas : Team Xperia Play de Paraguay. v1.0 estable / Diciembre de 2026
            val developerName = "Creado por Ti (Xperia Play Emu Team)"
            AlertDialog.Builder(this)
                .setTitle("Acerca del Desarrollador")
                .setMessage("Xperia Play Emulator v1.0\n\nDesarrollador:\n$developerName\n\nMotor gráfico y controles nativos en Kotlin & C++.")
                .setPositiveButton("Cerrar", null)
                .show()
        }

        findViewById<Button>(R.id.btn_launch_emu).setOnClickListener {
            prefs.edit()
                .putBoolean("vibrate", chkVibrate.isChecked)
                .putBoolean("show_touchpads", chkTouchpads.isChecked)
                .putInt("opacity", seekOpacity.progress.coerceAtLeast(15))
                .putString("bios_uri", selectedBiosUri)
                .putString("system_uri", selectedSystemUri)
                .putString("game_uri", selectedGameUri)
                .apply()

            val intent = Intent(this, MainActivity::class.java).apply {
                putExtra("BIOS_URI", selectedBiosUri)
                putExtra("SYSTEM_URI", selectedSystemUri)
                putExtra("GAME_URI", selectedGameUri)
            }
            startActivity(intent)
        }
    }

    private fun updateStatusText() {
        val biosText = if (selectedBiosUri.isNotEmpty()) "BIOS: ✓" else "BIOS: Sin cargar"
        val gameText = if (selectedGameUri.isNotEmpty()) "Juego: ✓" else "Juego: Ninguno"
        txtStatus.text = "$biosText  |  $gameText"
    }

    private fun hideSystemBars() {
        WindowCompat.setDecorFitsSystemWindows(window, false)
        val controller = WindowInsetsControllerCompat(window, window.decorView)
        controller.hide(WindowInsetsCompat.Type.systemBars())
        controller.systemBarsBehavior = WindowInsetsControllerCompat.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
    }
}
