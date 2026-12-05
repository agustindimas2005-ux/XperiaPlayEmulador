package com.tuempresa.xperiaplayemu

import android.graphics.*

enum class ControlId(val label: String, val retroId: Int, val isAnalog: Boolean = false, val isPill: Boolean = false) {
    DPAD("DPAD", -1), ACTIONS("ACTIONS", -2),
    STICK_L("L-STICK", 0, true), STICK_R("R-STICK", 1, true),
    L1("L1", 10, false, true), R1("R1", 11, false, true),
    L2("L2", 12, false, true), R2("R2", 13, false, true),
    SELECT("SELECT", 2, false, true), START("START", 3, false, true),
    XVEE_V2("XVEE V2", -99, false, true), MENU("⚙ AJUSTES", 14, false, true)
}

data class ControlItem(val id: ControlId, var cx: Float, var cy: Float, var scale: Float = 1.3f)

object GamepadRenderer {
    private val fillP = Paint(Paint.ANTI_ALIAS_FLAG).apply { style = Paint.Style.FILL }
    private val strokeP = Paint(Paint.ANTI_ALIAS_FLAG).apply { style = Paint.Style.STROKE }
    private val textP = Paint(Paint.ANTI_ALIAS_FLAG).apply { textAlign = Paint.Align.CENTER; typeface = Typeface.DEFAULT_BOLD }

    private fun cfg(pr: Boolean, a: Int, sel: Boolean, col: Int) {
        fillP.color = if (pr) Color.argb((a * 1.2f).toInt().coerceAtMost(230), 255, 255, 255) else Color.argb((a * 0.35f).toInt(), 20, 25, 35)
        strokeP.color = if (sel) Color.YELLOW else Color.argb(a, Color.red(col), Color.green(col), Color.blue(col))
        strokeP.strokeWidth = if (sel) 5f else 3f
    }

    fun drawItem(c: Canvas, it: ControlItem, u: Float, a: Int, sel: Boolean, edit: Boolean, pressed: Set<Int>, sticks: Array<PointF>) {
        val r = u * it.scale
        val symDist = r * 1.42f
        when (it.id) {
            ControlId.DPAD -> {
                listOf(Triple(0f, -symDist, 4 to "▲"), Triple(0f, symDist, 5 to "▼"), Triple(-symDist, 0f, 6 to "◀"), Triple(symDist, 0f, 7 to "▶")).forEach { (dx, dy, inf) ->
                    cfg(pressed.contains(inf.first), a, sel, Color.WHITE)
                    val rc = RectF(it.cx + dx - r * 0.72f, it.cy + dy - r * 0.72f, it.cx + dx + r * 0.72f, it.cy + dy + r * 0.72f)
                    c.drawRoundRect(rc, r * 0.25f, r * 0.25f, fillP); c.drawRoundRect(rc, r * 0.25f, r * 0.25f, strokeP)
                    textP.textSize = r * 0.65f; textP.color = Color.argb(a, 255, 255, 255); c.drawText(inf.second, it.cx + dx, it.cy + dy + r * 0.23f, textP)
                }
            }
            ControlId.ACTIONS -> {
                listOf(Triple(0f, -symDist, Triple(9, "△", Color.rgb(70, 235, 140))), Triple(symDist, 0f, Triple(8, "○", Color.rgb(255, 90, 90))),
                       Triple(0f, symDist, Triple(0, "✕", Color.rgb(90, 175, 255))), Triple(-symDist, 0f, Triple(1, "□", Color.rgb(255, 125, 205)))).forEach { (dx, dy, inf) ->
                    cfg(pressed.contains(inf.first), a, sel, Color.WHITE)
                    c.drawCircle(it.cx + dx, it.cy + dy, r * 0.75f, fillP); c.drawCircle(it.cx + dx, it.cy + dy, r * 0.75f, strokeP)
                    textP.textSize = r * 0.75f; textP.color = Color.argb(a, Color.red(inf.third), Color.green(inf.third), Color.blue(inf.third))
                    c.drawText(inf.second, it.cx + dx, it.cy + dy + r * 0.26f, textP)
                }
            }
            ControlId.STICK_L, ControlId.STICK_R -> {
                val rad = r * 1.40f; val pos = sticks[it.id.retroId]
                cfg(false, a, sel, Color.WHITE); c.drawCircle(it.cx, it.cy, rad, fillP); c.drawCircle(it.cx, it.cy, rad, strokeP)
                fillP.color = Color.argb((a * 0.85f).toInt(), 230, 240, 255)
                c.drawCircle(it.cx + pos.x * rad * 0.52f, it.cy + pos.y * rad * 0.52f, rad * 0.42f, fillP)
                c.drawCircle(it.cx + pos.x * rad * 0.52f, it.cy + pos.y * rad * 0.52f, rad * 0.42f, strokeP)
            }
            ControlId.XVEE_V2 -> {
                val active = pressed.contains(it.id.retroId)
                val h = r * 0.90f
                val w = r * 2.15f
                val accent = if (active) Color.rgb(0, 230, 190) else Color.WHITE
                cfg(active, a, sel, accent)
                val rc = RectF(it.cx - w / 2f, it.cy - h / 2f, it.cx + w / 2f, it.cy + h / 2f)
                c.drawRoundRect(rc, h / 2f, h / 2f, fillP)
                c.drawRoundRect(rc, h / 2f, h / 2f, strokeP)
                textP.textSize = h * 0.40f
                textP.color = Color.argb(a, Color.red(accent), Color.green(accent), Color.blue(accent))
                c.drawText("XVEE V2", it.cx, it.cy + h * 0.15f, textP)
            }
            else -> {
                val isTrigger = (it.id == ControlId.L1 || it.id == ControlId.R1 || it.id == ControlId.L2 || it.id == ControlId.R2)
                val w = if (isTrigger) r * 2.1f else r * 2.0f; val h = r * 0.90f
                val lbl = if (it.id == ControlId.MENU && edit) "LISTO ✓" else it.id.label
                val col = if (it.id == ControlId.MENU) Color.CYAN else Color.WHITE
                cfg(pressed.contains(it.id.retroId), a, sel, col)
                val rc = RectF(it.cx - w / 2f, it.cy - h / 2f, it.cx + w / 2f, it.cy + h / 2f)
                c.drawRoundRect(rc, h / 2f, h / 2f, fillP); c.drawRoundRect(rc, h / 2f, h / 2f, strokeP)
                textP.textSize = h * 0.40f; textP.color = Color.argb(a, Color.red(col), Color.green(col), Color.blue(col))
                c.drawText(lbl, it.cx, it.cy + h * 0.15f, textP)
            }
        }
    }
}
