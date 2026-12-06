package com.tuempresa.ps1emu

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

    private lateinit var txtStatusPs1: TextView
    private var selectedBiosPath: String = ""
    private var selectedGamePath: String = ""

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        hideSystemBars()
        setContentView(R.layout.activity_launcher)

        requestAllStoragePermissions()

        migrateLegacyPreferences()
        val prefs = getSharedPreferences("PS1EmuPrefs", Context.MODE_PRIVATE)
        txtStatusPs1 = findViewById(R.id.txt_status_ps1)

        selectedBiosPath = prefs.getString("bios_path", "") ?: ""
        selectedGamePath = prefs.getString("game_path", "") ?: ""
        updateStatusText()

        findViewById<Button>(R.id.btn_select_bios).setOnClickListener {
            openBuiltInFileBrowser(Environment.getExternalStorageDirectory(), "Selecciona BIOS PS1 (.bin)") { file ->
                selectedBiosPath = file.absolutePath
                updateStatusText()
            }
        }

        findViewById<Button>(R.id.btn_select_game).setOnClickListener {
            openBuiltInFileBrowser(Environment.getExternalStorageDirectory(), "Selecciona Juego PS1 (.chd / .bin / .iso)") { file ->
                selectedGamePath = file.absolutePath
                updateStatusText()
            }
        }

        findViewById<Button>(R.id.btn_developer).setOnClickListener {
            AlertDialog.Builder(this)
                .setTitle("Acerca del desarrollador")
                .setMessage("Emulador de PlayStation 1\n\nDesarrollador:\nAgustín Dimas\n\nMotor de emulación: SwanStation.")
                .setPositiveButton("Cerrar", null)
                .show()
        }

        findViewById<Button>(R.id.btn_launch_ps1).setOnClickListener {
            savePaths(prefs)
            startActivity(Intent(this, MainActivity::class.java).apply {
                putExtra("BIOS_PATH", selectedBiosPath)
                putExtra("GAME_PATH", selectedGamePath)
            })
        }
    }

    private fun migrateLegacyPreferences() {
        val legacy = getSharedPreferences("XperiaEmuPrefs", Context.MODE_PRIVATE)
        val current = getSharedPreferences("PS1EmuPrefs", Context.MODE_PRIVATE)
        if (current.getBoolean("legacy_preferences_migrated", false)) return

        val editor = current.edit()
        legacy.all.forEach { (key, value) ->
            if (!current.contains(key)) {
                when (value) {
                    is Boolean -> editor.putBoolean(key, value)
                    is Int -> editor.putInt(key, value)
                    is Long -> editor.putLong(key, value)
                    is Float -> editor.putFloat(key, value)
                    is String -> editor.putString(key, value)
                    is Set<*> -> {
                        @Suppress("UNCHECKED_CAST")
                        editor.putStringSet(key, (value as Set<String>).toMutableSet())
                    }
                }
            }
        }
        editor.putBoolean("legacy_preferences_migrated", true).apply()
    }

    private fun savePaths(prefs: android.content.SharedPreferences) {
        prefs.edit()
            .putString("bios_path", selectedBiosPath)
            .putString("game_path", selectedGamePath)
            .apply()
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
        for (file in sorted) {
            if (file.isDirectory) {
                items.add("📁 ${file.name}/")
                targets.add(file)
            } else {
                items.add("🎮 ${file.name} (${file.length() / (1024 * 1024)} MB)")
                targets.add(file)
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
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R && !Environment.isExternalStorageManager()) {
            AlertDialog.Builder(this)
                .setTitle("Permiso requerido")
                .setMessage("Este permiso permite al emulador leer tus juegos y acceder a los archivos que selecciones. No se eliminarán tus partidas ni configuraciones.")
                .setPositiveButton("Permitir") { _, _ ->
                    try {
                        startActivity(Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION, Uri.parse("package:$packageName")))
                    } catch (_: Exception) {
                        startActivity(Intent(Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION))
                    }
                }
                .setNegativeButton("Luego", null)
                .show()
        } else if (Build.VERSION.SDK_INT < Build.VERSION_CODES.R &&
            ContextCompat.checkSelfPermission(this, Manifest.permission.READ_EXTERNAL_STORAGE) != PackageManager.PERMISSION_GRANTED
        ) {
            ActivityCompat.requestPermissions(
                this,
                arrayOf(Manifest.permission.READ_EXTERNAL_STORAGE, Manifest.permission.WRITE_EXTERNAL_STORAGE),
                101
            )
        }
    }

    private fun updateStatusText() {
        val biosName = if (selectedBiosPath.isNotEmpty()) File(selectedBiosPath).name else "Sin cargar"
        val gameName = if (selectedGamePath.isNotEmpty()) File(selectedGamePath).name else "Ninguno"
        txtStatusPs1.text = "BIOS: $biosName\nJuego listo para iniciar: $gameName"
    }

    override fun onResume() {
        super.onResume()
        hideSystemBars()
    }

    override fun onWindowFocusChanged(hasFocus: Boolean) {
        super.onWindowFocusChanged(hasFocus)
        if (hasFocus) hideSystemBars()
    }

    private fun hideSystemBars() {
        WindowCompat.setDecorFitsSystemWindows(window, false)
        val controller = WindowInsetsControllerCompat(window, window.decorView)
        controller.hide(WindowInsetsCompat.Type.systemBars())
        controller.systemBarsBehavior = WindowInsetsControllerCompat.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
    }
}
