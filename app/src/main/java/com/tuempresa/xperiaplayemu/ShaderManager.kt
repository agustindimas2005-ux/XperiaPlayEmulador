package com.tuempresa.xperiaplayemu

import android.app.Activity
import android.app.AlertDialog
import android.os.Build
import android.os.Environment
import android.widget.Toast
import java.io.File

object ShaderManager {
    private val appRoot: File
        get() = File(Environment.getExternalStorageDirectory(), "Xperia Play")
    val shaderFolder: File
        get() = File(appRoot, "Shaders")

    fun ensureFolders(): Boolean {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R &&
            !Environment.isExternalStorageManager()) return false
        val ready = (appRoot.isDirectory || appRoot.mkdirs()) &&
            (shaderFolder.isDirectory || shaderFolder.mkdirs())
        if (ready) {
            val guide = File(shaderFolder, "LEEME.txt")
            if (!guide.exists()) {
                try {
                    guide.writeText(
                        "Shaders compatibles de Xperia Play Emu\\n\\n" +
                        "Formatos admitidos: .frag, .fs y .fsh escritos para GLSL ES 1.00.\\n" +
                        "Deben declarar uniform sampler2D uTexture y varying vec2 vTexCoord, " +
                        "y escribir el color final con gl_FragColor.\\n" +
                        "No se admiten presets .glslp/.slangp, shaders Slang, SPIR-V ni cadenas multipaso.\\n"
                    )
                } catch (_: Exception) { }
            }
        }
        return ready
    }

    private fun supportedShaders(): List<File> {
        if (!ensureFolders()) return emptyList()
        return shaderFolder.listFiles()
            ?.filter { it.isFile && it.extension.lowercase() in setOf("frag", "fs", "fsh") }
            ?.filter {
                try {
                    val source = it.readText()
                    source.contains("void main") &&
                        source.contains("gl_FragColor") &&
                        source.contains("uTexture") &&
                        source.contains("vTexCoord")
                } catch (_: Exception) { false }
            }
            ?.sortedBy { it.name.lowercase() }
            ?: emptyList()
    }

    fun showPicker(
        activity: Activity,
        currentPath: String?,
        onSelected: (String?) -> Unit
    ) {
        if (!ensureFolders()) {
            Toast.makeText(activity,
                "Concede el permiso de almacenamiento que solicita Xperia Play Emu para crear Xperia Play/Shaders.",
                Toast.LENGTH_LONG).show()
            return
        }

        val files = supportedShaders()
        val labels = arrayOf("Desactivar shader") + files.map { it.name }
        val selected = if (currentPath == null) 0 else
            (files.indexOfFirst { it.absolutePath == currentPath } + 1).coerceAtLeast(0)

        AlertDialog.Builder(activity)
            .setTitle("Shaders externos")
            .setMessage("Carpeta: Almacenamiento interno/Xperia Play/Shaders\n\nSolo se muestran shaders fragment GLSL ES 2.0 compatibles (.frag, .fs, .fsh).")
            .setSingleChoiceItems(labels, selected) { dialog, which ->
                onSelected(if (which == 0) null else files[which - 1].absolutePath)
                dialog.dismiss()
            }
            .setNegativeButton("Cerrar", null)
            .show()
    }
}
