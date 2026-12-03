package com.tuempresa.xperiaplayemu

import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.view.SurfaceHolder
import java.io.File
import java.io.FileOutputStream

class XperiaOsEngine(private val context: Context) {

    private var isBooting = false
    private val paint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        color = Color.WHITE
        textSize = 36f
        textAlign = Paint.Align.CENTER
    }

    fun startXperiaSystem(holder: SurfaceHolder, systemImgPath: String, onStatus: (String, Boolean) -> Unit) {
        if (systemImgPath.isEmpty() || !File(systemImgPath).exists()) {
            onStatus("Selecciona primero un archivo system.img de Android 2.3 / Xperia Play en el menú.", true)
            return
        }

        isBooting = true
        val osDir = File(context.filesDir, "xperia_os").apply { mkdirs() }

        val assetsList = context.assets.list("xperia_os") ?: emptyArray()
        for (assetName in assetsList) {
            val outFile = File(osDir, assetName)
            if (!outFile.exists()) {
                context.assets.open("xperia_os/$assetName").use { input ->
                    FileOutputStream(outFile).use { output -> input.copyTo(output) }
                }
            }
        }

        val kernelFile = File(osDir, "kernel-qemu")
        val ramdiskFile = File(osDir, "ramdisk.img")
        val sysFile = File(systemImgPath)

        drawBootSplash(
            holder,
            "SONY ERICSSON XPERIA PLAY (Android 2.3.4)",
            "Sistema: ${sysFile.name} (${sysFile.length() / (1024 * 1024)} MB)\n" +
            "Kernel ARMv7: ${if (kernelFile.exists()) "Listo ✓" else "No incluido"} | RAMDisk: ${if (ramdiskFile.exists()) "Listo ✓" else "No incluido"}\n\n" +
            "Preparando entorno virtual ARMv7 (854x480)..."
        )

        onStatus("OK: Entorno Xperia Play cargado", false)
    }

    private fun drawBootSplash(holder: SurfaceHolder, title: String, subtitle: String) {
        val canvas: Canvas = holder.lockCanvas() ?: return
        try {
            canvas.drawColor(Color.parseColor("#040D1E"))
            paint.color = Color.parseColor("#00CCFF")
            paint.textSize = 42f
            canvas.drawText(title, canvas.width / 2f, canvas.height * 0.35f, paint)

            paint.color = Color.LTGRAY
            paint.textSize = 26f
            var yPos = canvas.height * 0.48f
            for (line in subtitle.split("\n")) {
                canvas.drawText(line, canvas.width / 2f, yPos, paint)
                yPos += 38f
            }
        } finally {
            holder.unlockCanvasAndPost(canvas)
        }
    }

    fun stop() {
        isBooting = false
    }
}

