package com.tuempresa.xperiaplayemu

import android.Manifest
import android.app.AlertDialog
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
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
import androidx.appcompat.app.AppCompatActivity
import androidx.core.app.ActivityCompat
import androidx.core.content.ContextCompat
import androidx.core.view.WindowCompat
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.WindowInsetsControllerCompat
import java.io.File

class LauncherActivity : AppCompatActivity() {

    private lateinit var txtStatus: TextView
    private var selectedBiosPath: String = ""
    private var selectedSystemPath: String = ""
    private var selectedGamePath: String = ""

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        hideSystemBars()
        setContentView(R.layout.activity_launcher)

        requestAllStoragePermissions()

        val prefs = getSharedPreferences("XperiaEmuPrefs", Context.MODE_PRIVATE)
        txtStatus = findViewById(R.id.txt_status)

        val chkVibrate = findViewById<CheckBox>(R.id.chk_vibrate)
        val chkTouchpads = findViewById<CheckBox>(R.id.chk_touchpads)
        val seekOpacity = findViewById<SeekBar>(R.id.seek_opacity)
        val seekScale = findViewById<SeekBar>(R.id.seek_scale)
        val txtScaleLabel = findViewById<TextView>(R.id.txt_scale_label)

        chkVibrate.isChecked = prefs.getBoolean("vibrate", true)
        chkTouchpads.isChecked = prefs.getBoolean("show_touchpads", true)
        seekOpacity.progress = prefs.getInt("opacity", 75)
        seekScale.progress = prefs.getInt("btn_scale", 30)
        txtScaleLabel.text = "Tamaño de los controles: ${70 + seekScale.progress}%"

        seekScale.setOnSeekBarChangeListener(object : SeekBar.OnSeekBarChangeListener {
            override fun onProgressChanged(s: SeekBar?, p: Int, f: Boolean) {
                txtScaleLabel.text = "Tamaño de los controles: ${70 + p}%"
            }
            override fun onStartTrackingTouch(s: SeekBar?) {}
            override fun onStopTrackingTouch(s: SeekBar?) {}
        })

        selectedBiosPath = prefs.getString("bios_path", "") ?: ""
        selectedSystemPath = prefs.getString("system_path", "") ?: ""
        selectedGamePath = prefs.getString("game_path", "") ?: ""
        updateStatusText()

        findViewById<Button>(R.id.btn_select_bios).setOnClickListener {
            openBuiltInFileBrowser(Environment.getExternalStorageDirectory(), "Selecciona BIOS PS1 (.bin)") { file ->
                selectedBiosPath = file.absolutePath
                updateStatusText()
            }
        }

        findViewById<Button>(R.id.btn_select_game).setOnClickListener {
            openBuiltInFileBrowser(Environment.getExternalStorageDirectory(), "Selecciona Juego (.chd / .bin / .iso)") { file ->
                selectedGamePath = file.absolutePath
                updateStatusText()
            }
        }

        findViewById<Button>(R.id.btn_select_system).setOnClickListener {
            openBuiltInFileBrowser(Environment.getExternalStorageDirectory(), "Selecciona Sistema (.img)") { file ->
                selectedSystemPath = file.absolutePath
                updateStatusText()
            }
        }

        findViewById<Button>(R.id.btn_developer).setOnClickListener {
            val developerName = "Agustín Dimas"
            AlertDialog.Builder(this)
                .setTitle("Acerca del Desarrollador")
                .setMessage("Xperia Play Emulator v1.0\n\nDesarrollador:\n$developerName\n\nMotor gráfico, audio OpenSL ES y controles nativos en Kotlin & C++.")
                .setPositiveButton("Cerrar", null)
                .show()
        }

        findViewById<Button>(R.id.btn_launch_emu).setOnClickListener {
            prefs.edit()
                .putBoolean("vibrate", chkVibrate.isChecked)
                .putBoolean("show_touchpads", chkTouchpads.isChecked)
                .putInt("opacity", seekOpacity.progress.coerceAtLeast(15))
                .putInt("btn_scale", seekScale.progress)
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

    private fun openBuiltInFileBrowser(dir: File, title: String, onFileChosen: (File) -> Unit) {
        if (!hasStoragePermission()) {
            requestAllStoragePermissions()
            return
        }
        val rawList = dir.listFiles()?.filter { !it.name.startsWith(".") } ?: emptyList()
        val sorted = rawList.sortedWith(compareBy({ !it.isDirectory }, { it.name.lowercase() }))
        val items = mutableListOf<String>()
        val targets = mutableListOf<File?>()

        if (dir.parentFile != null && dir.absolutePath != Environment.getExternalStorageDirectory().absolutePath) {
            items.add("⬅ .. (Carpeta anterior)")
            targets.add(dir.parentFile)
        }
        for (f in sorted) {
            if (f.isDirectory) {
                items.add("📁 ${f.name}/")
                targets.add(f)
            } else {
                val sizeMb = f.length() / (1024 * 1024)
                items.add("🎮 ${f.name} (${sizeMb} MB)")
                targets.add(f)
            }
        }
        if (items.isEmpty()) {
            Toast.makeText(this, "Carpeta vacía", Toast.LENGTH_SHORT).show()
            return
        }
        AlertDialog.Builder(this)
            .setTitle("$title\n${dir.name}/")
            .setItems(items.toTypedArray()) { _, which ->
                val chosen = targets[which] ?: return@setItems
                if (chosen.isDirectory) openBuiltInFileBrowser(chosen, title, onFileChosen)
                else onFileChosen(chosen)
            }
            .setNegativeButton("Cancelar", null)
            .show()
    }

    private fun hasStoragePermission(): Boolean {
        return if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) Environment.isExternalStorageManager()
        else ContextCompat.checkSelfPermission(this, Manifest.permission.READ_EXTERNAL_STORAGE) == PackageManager.PERMISSION_GRANTED
    }

    private fun requestAllStoragePermissions() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            if (!Environment.isExternalStorageManager()) {
                AlertDialog.Builder(this)
                    .setTitle("Permiso Requerido")
                    .setMessage("Activa el acceso a todos los archivos para leer tus carpetas directamente.")
                    .setPositiveButton("Permitir") { _, _ ->
                        try {
                            startActivity(Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION, Uri.parse("package:$packageName")))
                        } catch (_: Exception) {
                            startActivity(Intent(Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION))
                        }
                    }
                    .setNegativeButton("Luego", null)
                    .show()
            }
        } else if (ContextCompat.checkSelfPermission(this, Manifest.permission.READ_EXTERNAL_STORAGE) != PackageManager.PERMISSION_GRANTED) {
            ActivityCompat.requestPermissions(this, arrayOf(Manifest.permission.READ_EXTERNAL_STORAGE, Manifest.permission.WRITE_EXTERNAL_STORAGE), 101)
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
