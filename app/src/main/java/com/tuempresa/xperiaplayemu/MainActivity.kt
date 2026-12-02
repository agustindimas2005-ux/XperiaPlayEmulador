package com.tuempresa.xperiaplayemu

import android.app.AlertDialog
import android.content.Context
import android.content.Intent
import android.net.Uri
import android.os.Build
import android.os.Bundle
import android.os.Environment
import android.provider.Settings
import android.widget.Button
import android.widget.CheckBox
import android.widget.SeekBar
import android.widget.TextView
import android.widget.Toast
import androidx.activity.result.contract.ActivityResultContracts
import androidx.appcompat.app.AppCompatActivity
import androidx.core.view.WindowCompat
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.WindowInsetsControllerCompat
import java.io.File

class LauncherActivity : AppCompatActivity() {

    private lateinit var txtStatus: TextView
    private var selectedBiosPath: String = ""
    private var selectedSystemPath: String = ""
    private var selectedGamePath: String = ""

    private fun resolveRealPath(uri: Uri): String {
        val docId = uri.lastPathSegment ?: return ""
        if (docId.startsWith("primary:")) {
            val relPath = docId.substringAfter("primary:")
            return "${Environment.getExternalStorageDirectory().absolutePath}/$relPath"
        }
        val path = uri.path ?: return ""
        if (path.contains("/document/primary:")) {
            val relPath = path.substringAfter("/document/primary:")
            return "${Environment.getExternalStorageDirectory().absolutePath}/$relPath"
        }
        return ""
    }

    private val pickBiosLauncher = registerForActivityResult(ActivityResultContracts.OpenDocument()) { uri: Uri? ->
        uri?.let {
            val realPath = resolveRealPath(it)
            if (realPath.isNotEmpty() && File(realPath).exists()) {
                selectedBiosPath = realPath
                updateStatusText()
            } else {
                Toast.makeText(this, "Usa el almacenamiento interno para elegir la BIOS", Toast.LENGTH_LONG).show()
            }
        }
    }

    private val pickSystemLauncher = registerForActivityResult(ActivityResultContracts.OpenDocument()) { uri: Uri? ->
        uri?.let {
            val realPath = resolveRealPath(it)
            if (realPath.isNotEmpty()) {
                selectedSystemPath = realPath
                updateStatusText()
            }
        }
    }

    private val pickGameLauncher = registerForActivityResult(ActivityResultContracts.OpenDocument()) { uri: Uri? ->
        uri?.let {
            val realPath = resolveRealPath(it)
            if (realPath.isNotEmpty() && File(realPath).exists()) {
                selectedGamePath = realPath
                updateStatusText()
            } else {
                Toast.makeText(this, "Selecciona el juego desde la memoria interna", Toast.LENGTH_LONG).show()
            }
        }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        hideSystemBars()
        setContentView(R.layout.activity_launcher)

        checkStoragePermission()

        val prefs = getSharedPreferences("XperiaEmuPrefs", Context.MODE_PRIVATE)
        txtStatus = findViewById(R.id.txt_status)

        val chkVibrate = findViewById<CheckBox>(R.id.chk_vibrate)
        val chkTouchpads = findViewById<CheckBox>(R.id.chk_touchpads)
        val seekOpacity = findViewById<SeekBar>(R.id.seek_opacity)

        chkVibrate.isChecked = prefs.getBoolean("vibrate", true)
        chkTouchpads.isChecked = prefs.getBoolean("show_touchpads", true)
        seekOpacity.progress = prefs.getInt("opacity", 60)
        selectedBiosPath = prefs.getString("bios_path", "") ?: ""
        selectedSystemPath = prefs.getString("system_path", "") ?: ""
        selectedGamePath = prefs.getString("game_path", "") ?: ""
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
                .putString("bios_path", selectedBiosPath)
                .putString("system_path", selectedSystemPath)
                .putString("game_path", selectedGamePath)
                .apply()

            val intent = Intent(this, MainActivity::class.java).apply {
                putExtra("BIOS_PATH", selectedBiosPath)
                putExtra("SYSTEM_PATH", selectedSystemPath)
                putExtra("GAME_PATH", selectedGamePath)
            }
            startActivity(intent)
        }
    }

    private fun checkStoragePermission() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            if (!Environment.isExternalStorageManager()) {
                AlertDialog.Builder(this)
                    .setTitle("Permiso de Almacenamiento Directo")
                    .setMessage("Para ejecutar los juegos directamente sin copiarlos ni ocupar espacio extra, activa el acceso a todos los archivos para Xperia Play Emu.")
                    .setPositiveButton("Activar") { _, _ ->
                        val intent = Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION).apply {
                            data = Uri.parse("package:$packageName")
                        }
                        startActivity(intent)
                    }
                    .setNegativeButton("Cancelar", null)
                    .show()
            }
        }
    }

    private fun updateStatusText() {
        val biosName = if (selectedBiosPath.isNotEmpty()) File(selectedBiosPath).name else "Sin cargar"
        val gameName = if (selectedGamePath.isNotEmpty()) File(selectedGamePath).name else "Ninguno"
        txtStatus.text = "BIOS: $biosName  |  Juego: $gameName"
    }

    private fun hideSystemBars() {
        WindowCompat.setDecorFitsSystemWindows(window, false)
        val controller = WindowInsetsControllerCompat(window, window.decorView)
        controller.hide(WindowInsetsCompat.Type.systemBars())
        controller.systemBarsBehavior = WindowInsetsControllerCompat.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
    }
}
