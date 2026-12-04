package com.tuempresa.xperiaplayemu

import android.app.Activity
import android.app.AlertDialog
import android.content.Context
import android.net.Uri
import android.os.Build
import android.os.Environment
import android.widget.Toast
import androidx.documentfile.provider.DocumentFile
import java.io.File
import java.io.FileOutputStream

object ShaderManager {
    private const val PREFS = "XperiaEmuPrefs"
    private const val TREE_URI_KEY = "shader_tree_uri"

    private data class ShaderEntry(
        val name: String,
        val nativePath: String,
        val sourceFile: File? = null,
        val document: DocumentFile? = null
    )

    private val appRoot: File
        get() = File(Environment.getExternalStorageDirectory(), "Xperia Play")
    private val directShaderFolder: File
        get() = File(appRoot, "Shaders")

    fun hasTreeGrant(context: Context): Boolean =
        !context.getSharedPreferences(PREFS, Context.MODE_PRIVATE)
            .getString(TREE_URI_KEY, null).isNullOrBlank()

    fun hasFolder(context: Context): Boolean {
        return if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            directShaderFolder.isDirectory
        } else {
            getDocumentShaderFolder(context)?.isDirectory == true
        }
    }

    fun saveTreeGrant(context: Context, uri: Uri) {
        context.getSharedPreferences(PREFS, Context.MODE_PRIVATE)
            .edit().putString(TREE_URI_KEY, uri.toString()).apply()
    }

    private fun getDocumentRoot(context: Context): DocumentFile? {
        val value = context.getSharedPreferences(PREFS, Context.MODE_PRIVATE)
            .getString(TREE_URI_KEY, null) ?: return null
        return try { DocumentFile.fromTreeUri(context, Uri.parse(value)) } catch (_: Exception) { null }
    }

    private fun getDocumentShaderFolder(context: Context): DocumentFile? {
        val root = getDocumentRoot(context) ?: return null
        val app = root.findFile("Xperia Play") ?: return null
        return app.findFile("Shaders")
    }

    fun ensureFolders(context: Context): Boolean {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            if (!Environment.isExternalStorageManager()) return false
            return (appRoot.isDirectory || appRoot.mkdirs()) &&
                (directShaderFolder.isDirectory || directShaderFolder.mkdirs())
        }

        val root = getDocumentRoot(context) ?: return false
        val app = root.findFile("Xperia Play") ?: root.createDirectory("Xperia Play") ?: return false
        val shaders = app.findFile("Shaders") ?: app.createDirectory("Shaders")
        return shaders?.isDirectory == true
    }

    private fun validShader(source: String): Boolean {
        return source.contains("void main") &&
            source.contains("gl_FragColor") &&
            source.contains("uTexture") &&
            source.contains("vTexCoord") &&
            (!source.contains("#version") || source.trimStart().startsWith("#version 100"))
    }

    private fun cachedPath(context: Context, name: String): String {
        val folder = File(context.filesDir, "external_shaders")
        if (!folder.exists()) folder.mkdirs()
        val safe = name.replace(Regex("[^A-Za-z0-9._-]"), "_")
        return File(folder, safe).absolutePath
    }

    private fun supportedShaders(activity: Activity): List<ShaderEntry> {
        if (!ensureFolders(activity)) return emptyList()
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            return directShaderFolder.listFiles()
                ?.filter { it.isFile && it.extension.lowercase() in setOf("frag", "fs", "fsh") }
                ?.mapNotNull { file ->
                    val source = try { file.readText() } catch (_: Exception) { return@mapNotNull null }
                    if (validShader(source)) ShaderEntry(file.name, file.absolutePath, sourceFile = file) else null
                }
                ?.sortedBy { it.name.lowercase() }
                ?: emptyList()
        }

        val folder = getDocumentShaderFolder(activity) ?: return emptyList()
        return folder.listFiles()
            .filter { it.isFile && (it.name?.substringAfterLast('.', "")?.lowercase() ?: "") in setOf("frag", "fs", "fsh") }
            .mapNotNull { doc ->
                val source = try {
                    activity.contentResolver.openInputStream(doc.uri)?.bufferedReader()?.use { it.readText() }
                } catch (_: Exception) { null } ?: return@mapNotNull null
                val name = doc.name ?: return@mapNotNull null
                if (validShader(source)) ShaderEntry(name, cachedPath(activity, name), document = doc) else null
            }
            .sortedBy { it.name.lowercase() }
    }

    private fun copyDocumentToPrivateFile(activity: Activity, entry: ShaderEntry): String? {
        val doc = entry.document ?: return entry.nativePath
        return try {
            val target = File(entry.nativePath)
            target.parentFile?.mkdirs()
            activity.contentResolver.openInputStream(doc.uri)?.use { input ->
                FileOutputStream(target).use { output -> input.copyTo(output) }
            } ?: return null
            target.absolutePath
        } catch (_: Exception) { null }
    }

    fun showPicker(
        activity: Activity,
        currentPath: String?,
        onSelected: (String?) -> Unit
    ) {
        if (!ensureFolders(activity)) {
            val message = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R)
                "Concede el permiso de almacenamiento que solicita Xperia Play Emu."
            else
                "Primero selecciona la raíz del almacenamiento interno desde el aviso de la aplicación."
            Toast.makeText(activity, message, Toast.LENGTH_LONG).show()
            return
        }

        val files = supportedShaders(activity)
        val labels = arrayOf("Desactivar shader") + files.map { it.name }
        val selected = if (currentPath == null) 0 else
            (files.indexOfFirst { it.nativePath == currentPath } + 1).coerceAtLeast(0)

        AlertDialog.Builder(activity)
            .setTitle("Shaders externos")
            .setMessage(
                "Carpeta: Almacenamiento interno/Xperia Play/Shaders\n\n" +
                "Solo aparecen shaders fragment GLSL ES 1.00 compatibles (.frag, .fs, .fsh)."
            )
            .setSingleChoiceItems(labels, selected) { dialog, which ->
                if (which == 0) {
                    onSelected(null)
                } else {
                    val path = copyDocumentToPrivateFile(activity, files[which - 1])
                    if (path == null) {
                        Toast.makeText(activity, "No se pudo leer el shader seleccionado.", Toast.LENGTH_LONG).show()
                    } else {
                        onSelected(path)
                    }
                }
                dialog.dismiss()
            }
            .setNegativeButton("Cerrar", null)
            .show()
    }
}
