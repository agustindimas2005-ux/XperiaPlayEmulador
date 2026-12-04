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
    private lateinit var txtStatusXperia: TextView
    private var selectedBiosPath: String = ""
    private var selectedSystemPath: String = ""
    private var selectedGamePath: String = ""

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        hideSystemBars()
        setContentView(R.layout.activity_launcher)

        requestAllStoragePermissions()

        val prefs = getSharedPreferences("XperiaEmuPrefs", Context.MODE_PRIVATE)
        txtStatusPs1 = findViewById(R.id.txt_status_ps1)
        txtStatusXperia = findViewById(R.id.txt_status_xperia)

        selectedBiosPath = prefs.getString("bios_path", "") ?: ""
        selectedSystemPath = prefs.getString("system_path", "") ?: ""
        selectedGamePath = prefs.getString("game_path", "") ?: ""
        updateStatusText()

        findViewById<Button>(R.id.btn_select_bios).setOnClickListener {
            openBuiltInFileBrowser(Environment.getExternalStorageDirectory(), "Selecciona BIOS PS1 (.bin)") { file ->
                selectedBiosPath = file.absolutePath; updateStatusText()
            }
        }

        findViewById<Button>(R.id.btn_select_game).setOnClickListener {
            openBuiltInFileBrowser(Environment.getExternalStorageDirectory(), "Selecciona Juego PS1 (.chd / .bin / .iso)") { file ->
                selectedGamePath = file.absolutePath; updateStatusText()
            }
        }

        findViewById<Button>(R.id.btn_select_system).setOnClickListener {
            openBuiltInFileBrowser(Environment.getExternalStorageDirectory(), "Selecciona Sistema Android 2.3 (.img)") { file ->
                selectedSystemPath = file.absolutePath; updateStatusText()
            }
        }

        findViewById<Button>(R.id.btn_developer).setOnClickListener {
            AlertDialog.Builder(this)
                .setTitle("Acerca del Desarrollador")
                .setMessage("Xperia Play Emulator v1.0\n\nDesarrollador:\nAgustín Dimas\n\nMotor híbrido PS1 + Xperia Play OS en Kotlin & C++.")
                .setPositiveButton("Cerrar", null)
                .show()
        }

        findViewById<Button>(R.id.btn_launch_ps1).setOnClickListener {
            savePaths(prefs)
            startActivity(Intent(this, MainActivity::class.java).apply {
                putExtra("EMU_MODE", "PS1")
                putExtra("BIOS_PATH", selectedBiosPath)
                putExtra("GAME_PATH", selectedGamePath)
            })
        }

        findViewById<Button>(R.id.btn_launch_xperia).setOnClickListener {
            savePaths(prefs)
            startActivity(Intent(this, MainActivity::class.java).apply {
                putExtra("EMU_MODE", "XPERIA_OS")
                putExtra("SYSTEM_PATH", selectedSystemPath)
            })
        }
    }

    override fun onResume() {
        super.onResume()
        if (!hasStoragePermission()) return

        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            val prefs = getSharedPreferences("XperiaEmuPrefs", Context.MODE_PRIVATE)
            if (!ShaderManager.hasFolder(this) && !prefs.getBoolean("shader_folder_notice_shown", false)) {
                prefs.edit().putBoolean("shader_folder_notice_shown", true).apply()
                AlertDialog.Builder(this)
                    .setTitle("Carpeta de Xperia Play Emu")
                    .setMessage("La aplicación va a crear esta carpeta en la raíz del almacenamiento interno:\n\nXperia Play/Shaders\n\nAquí podrás colocar tus shaders compatibles. No se utilizará Android/data.")
                    .setPositiveButton("Crear carpeta") { _, _ ->
                        val ok = ShaderManager.ensureFolders(this)
                        Toast.makeText(this, if (ok) "Carpeta Xperia Play/Shaders creada" else "No se pudo crear la carpeta", Toast.LENGTH_LONG).show()
                    }
                    .setNegativeButton("Más tarde", null)
                    .show()
            } else {
                ShaderManager.ensureFolders(this)
            }
        } else if (!ShaderManager.hasTreeGrant(this)) {
            AlertDialog.Builder(this)
                .setTitle("Elegir almacenamiento interno")
                .setMessage("En Android 10, el permiso de lectura y escritura no permite crear carpetas libremente en la raíz. Selecciona una vez «Almacenamiento interno» en el selector oficial para crear allí Xperia Play/Shaders.")
                .setPositiveButton("Elegir carpeta") { _, _ ->
                    val intent = Intent(Intent.ACTION_OPEN_DOCUMENT_TREE).apply {
                        addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION or
                            Intent.FLAG_GRANT_WRITE_URI_PERMISSION or
                            Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION)
                    }
                    startActivityForResult(intent, 207)
                }
                .setNegativeButton("Más tarde", null)
                .show()
        } else {
            ShaderManager.ensureFolders(this)
        }
    }

    @Deprecated("Deprecated in Android API")
    override fun onActivityResult(requestCode: Int, resultCode: Int, data: Intent?) {
        super.onActivityResult(requestCode, resultCode, data)
        if (requestCode == 207 && resultCode == RESULT_OK) {
            val uri = data?.data ?: return
            val flags = data.flags and
                (Intent.FLAG_GRANT_READ_URI_PERMISSION or Intent.FLAG_GRANT_WRITE_URI_PERMISSION)
            try {
                contentResolver.takePersistableUriPermission(uri, flags)
                ShaderManager.saveTreeGrant(this, uri)
                val ok = ShaderManager.ensureFolders(this)
                Toast.makeText(this, if (ok) "Carpeta Xperia Play/Shaders creada" else "No se pudo crear la carpeta", Toast.LENGTH_LONG).show()
            } catch (_: Exception) {
                Toast.makeText(this, "No se pudo guardar el permiso de la carpeta.", Toast.LENGTH_LONG).show()
            }
        }
    }

    private fun savePaths(prefs: android.content.SharedPreferences) {
        prefs.edit()
            .putString("bios_path", selectedBiosPath)
            .putString("system_path", selectedSystemPath)
            .putString("game_path", selectedGamePath)
            .apply()
    }

    private fun openBuiltInFileBrowser(dir: File, title: String, onFileChosen: (File) -> Unit) {
        if (!hasStoragePermission()) { requestAllStoragePermissions(); return }
        val rawList = dir.listFiles()?.filter { !it.name.startsWith(".") } ?: emptyList()
        val sorted = rawList.sortedWith(compareBy({ !it.isDirectory }, { it.name.lowercase() }))
        val items = mutableListOf<String>()
        val targets = mutableListOf<File?>()

        if (dir.parentFile != null && dir.absolutePath != Environment.getExternalStorageDirectory().absolutePath) {
            items.add("⬅ .. (Carpeta anterior)"); targets.add(dir.parentFile)
        }
        for (f in sorted) {
            if (f.isDirectory) { items.add("📁 ${f.name}/"); targets.add(f) }
            else { items.add("🎮 ${f.name} (${f.length() / (1024 * 1024)} MB)"); targets.add(f) }
        }
        if (items.isEmpty()) { Toast.makeText(this, "Carpeta vacía", Toast.LENGTH_SHORT).show(); return }
        AlertDialog.Builder(this)
            .setTitle("$title\n${dir.name}/")
            .setItems(items.toTypedArray()) { _, which ->
                val chosen = targets[which] ?: return@setItems
                if (chosen.isDirectory) openBuiltInFileBrowser(chosen, title, onFileChosen) else onFileChosen(chosen)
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
                .setTitle("Permiso Requerido")
                .setMessage("Este permiso permite a Xperia Play Emu leer tus juegos y crear su carpeta pública en el almacenamiento interno:\\n\\nAlmacenamiento interno/Xperia Play/Shaders\\n\\nNo se creará nada dentro de Android/data.")
                .setPositiveButton("Permitir") { _, _ ->
                    try { startActivity(Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION, Uri.parse("package:$packageName"))) }
                    catch (_: Exception) { startActivity(Intent(Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION)) }
                }
                .setNegativeButton("Luego", null).show()
        } else if (Build.VERSION.SDK_INT < Build.VERSION_CODES.R && ContextCompat.checkSelfPermission(this, Manifest.permission.READ_EXTERNAL_STORAGE) != PackageManager.PERMISSION_GRANTED) {
            ActivityCompat.requestPermissions(this, arrayOf(Manifest.permission.READ_EXTERNAL_STORAGE, Manifest.permission.WRITE_EXTERNAL_STORAGE), 101)
        }
    }

    private fun updateStatusText() {
        val biosName = if (selectedBiosPath.isNotEmpty()) File(selectedBiosPath).name else "Sin cargar"
        val gameName = if (selectedGamePath.isNotEmpty()) File(selectedGamePath).name else "Ninguno"
        val sysName = if (selectedSystemPath.isNotEmpty()) File(selectedSystemPath).name else "No seleccionado"
        txtStatusPs1.text = "BIOS: $biosName  |  Juego: $gameName"
        txtStatusXperia.text = "Sistema: $sysName"
    }

    private fun hideSystemBars() {
        WindowCompat.setDecorFitsSystemWindows(window, false)
        val c = WindowInsetsControllerCompat(window, window.decorView)
        c.hide(WindowInsetsCompat.Type.systemBars())
        c.systemBarsBehavior = WindowInsetsControllerCompat.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
    }
}
