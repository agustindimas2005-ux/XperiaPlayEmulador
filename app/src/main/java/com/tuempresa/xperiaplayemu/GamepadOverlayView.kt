package com.tuempresa.xperiaplayemu

import android.content.Context
import android.graphics.*
import android.util.AttributeSet
import android.view.MotionEvent
import android.view.View
import kotlin.math.*

class GamepadOverlayView @JvmOverloads constructor(
    context: Context, attrs: AttributeSet? = null
) : View(context, attrs) {

    enum class ControlId(val label: String, val retroId: Int, val isAnalog: Boolean = false, val isPill: Boolean = false) {
        DPAD("DPAD", -1),
        ACTIONS("ACTIONS", -2),
        STICK_L("L-STICK", 0, isAnalog = true),
        STICK_R("R-STICK", 1, isAnalog = true),
        L1("L", 10, isPill = true),
        R1("R", 11, isPill = true),
        SELECT("SELECT", 2, isPill = true),
        START("START", 3, isPill = true),
        EDIT("EDITAR PAD", 14, isPill = true)
    }

    data class ControlItem(
        val id: ControlId,
        var cx: Float,
        var cy: Float,
        var scale: Float = 1.0f
    )

    var onButtonEvent: ((retroId: Int, pressed: Boolean) -> Unit)? = null
    var onAnalogEvent: ((padId: Int, nx: Float, ny: Float, active: Boolean) -> Unit)? = null
    var onEditToggle: ((editing: Boolean) -> Unit)? = null
    var onItemSelected: ((item: ControlItem) -> Unit)? = null

    var isEditMode = false
    var showAnalogs = true
    var globalAlpha = 0.75f
        set(value) { field = value; invalidate() }

    val items = mutableListOf<ControlItem>()
    var selectedItem: ControlItem? = null

    private val pressedButtons = mutableSetOf<Int>()
    private val stickPos = arrayOf(PointF(0f, 0f), PointF(0f, 0f))
    private val activePointers = mutableMapOf<Int, Pair<ControlId, Int>>() // pointerId -> (ControlId, subKey)
    private var draggingItem: ControlItem? = null
    private var dragOffsetX = 0f
    private var dragOffsetY = 0f
    private var initialized = false

    private val fillPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply { style = Paint.Style.FILL }
    private val strokePaint = Paint(Paint.ANTI_ALIAS_FLAG).apply { style = Paint.Style.STROKE; strokeWidth = 3.5f }
    private val textPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        color = Color.WHITE; textAlign = Paint.Align.CENTER; typeface = Typeface.DEFAULT_BOLD
    }

    override fun onSizeChanged(w: Int, h: Int, oldw: Int, oldh: Int) {
        super.onSizeChanged(w, h, oldw, oldh)
        if (!initialized && w > 0 && h > 0) {
            resetToDefaultPositions(w.toFloat(), h.toFloat(), loadSaved = true)
            initialized = true
        }
    }

    fun resetToDefaultPositions(w: Float = width.toFloat(), h: Float = height.toFloat(), loadSaved: Boolean = false) {
        val prefs = context.getSharedPreferences("XperiaEmuPrefs", Context.MODE_PRIVATE)
        val defScale = 0.7f + (prefs.getInt("btn_scale", 30) / 100f)

        val defaults = listOf(
            ControlItem(ControlId.L1, w * 0.08f, h * 0.11f, defScale),
            ControlItem(ControlId.R1, w * 0.92f, h * 0.11f, defScale),
            ControlItem(ControlId.DPAD, w * 0.13f, h * 0.56f, defScale),
            ControlItem(ControlId.ACTIONS, w * 0.87f, h * 0.56f, defScale),
            ControlItem(ControlId.STICK_L, w * 0.29f, h * 0.76f, defScale),
            ControlItem(ControlId.STICK_R, w * 0.71f, h * 0.76f, defScale),
            ControlItem(ControlId.SELECT, w * 0.41f, h * 0.91f, defScale),
            ControlItem(ControlId.EDIT, w * 0.50f, h * 0.91f, defScale),
            ControlItem(ControlId.START, w * 0.59f, h * 0.91f, defScale)
        )

        items.clear()
        for (it in defaults) {
            if (loadSaved) {
                it.cx = prefs.getFloat("gp_x_${it.id.name}", it.cx)
                it.cy = prefs.getFloat("gp_y_${it.id.name}", it.cy)
                it.scale = prefs.getFloat("gp_s_${it.id.name}", it.scale)
            }
            items.add(it)
        }
        invalidate()
    }

    fun saveLayout() {
        val ed = context.getSharedPreferences("XperiaEmuPrefs", Context.MODE_PRIVATE).edit()
        for (it in items) {
            ed.putFloat("gp_x_${it.id.name}", it.cx)
            ed.putFloat("gp_y_${it.id.name}", it.cy)
            ed.putFloat("gp_s_${it.id.name}", it.scale)
        }
        ed.apply()
    }

    override fun onDraw(canvas: Canvas) {
        val baseUnit = min(width, height) * 0.065f
        val alphaInt = (globalAlpha * 255).toInt().coerceIn(30, 255)

        for (item in items) {
            if (item.id.isAnalog && !showAnalogs) continue
            val r = baseUnit * item.scale
            val isSel = isEditMode && selectedItem == item

            when (item.id) {
                ControlId.DPAD -> drawDpad(canvas, item.cx, item.cy, r, alphaInt, isSel)
                ControlId.ACTIONS -> drawActions(canvas, item.cx, item.cy, r, alphaInt, isSel)
                ControlId.STICK_L -> drawStick(canvas, item.cx, item.cy, r * 1.45f, stickPos[0], alphaInt, isSel)
                ControlId.STICK_R -> drawStick(canvas, item.cx, item.cy, r * 1.45f, stickPos[1], alphaInt, isSel)
                else -> drawPill(canvas, item, r, alphaInt, isSel)
            }
        }
    }

    private fun setupPaints(pressed: Boolean, alphaInt: Int, selected: Boolean, strokeColor: Int = Color.WHITE) {
        fillPaint.color = if (pressed) Color.argb((alphaInt * 1.2f).toInt().coerceAtMost(230), 255, 255, 255)
        else Color.argb((alphaInt * 0.35f).toInt(), 20, 25, 35)
        strokePaint.color = if (selected) Color.YELLOW else Color.argb(alphaInt, Color.red(strokeColor), Color.green(strokeColor), Color.blue(strokeColor))
        strokePaint.strokeWidth = if (selected) 5f else 3f
    }

    private fun drawDpad(c: Canvas, cx: Float, cy: Float, r: Float, alpha: Int, sel: Boolean) {
        val arm = r * 1.35f
        val dirs = listOf(
            Triple(0f, -arm, 4 to "▲"),
            Triple(0f, arm, 5 to "▼"),
            Triple(-arm, 0f, 6 to "◀"),
            Triple(arm, 0f, 7 to "▶")
        )
        for ((dx, dy, info) in dirs) {
            val pressed = pressedButtons.contains(info.first)
            setupPaints(pressed, alpha, sel)
            val rect = RectF(cx + dx - r * 0.72f, cy + dy - r * 0.72f, cx + dx + r * 0.72f, cy + dy + r * 0.72f)
            c.drawRoundRect(rect, r * 0.25f, r * 0.25f, fillPaint)
            c.drawRoundRect(rect, r * 0.25f, r * 0.25f, strokePaint)
            textPaint.textSize = r * 0.65f
            textPaint.color = Color.argb(alpha, 255, 255, 255)
            c.drawText(info.second, cx + dx, cy + dy + r * 0.23f, textPaint)
        }
    }

    private fun drawActions(c: Canvas, cx: Float, cy: Float, r: Float, alpha: Int, sel: Boolean) {
        val dist = r * 1.45f
        val btns = listOf(
            Triple(0f, -dist, Triple(9, "△", Color.rgb(70, 235, 140))),
            Triple(dist, 0f, Triple(8, "○", Color.rgb(255, 90, 90))),
            Triple(0f, dist, Triple(0, "✕", Color.rgb(90, 175, 255))),
            Triple(-dist, 0f, Triple(1, "□", Color.rgb(255, 125, 205)))
        )
        for ((dx, dy, info) in btns) {
            val pressed = pressedButtons.contains(info.first)
            setupPaints(pressed, alpha, sel)
            c.drawCircle(cx + dx, cy + dy, r * 0.78f, fillPaint)
            c.drawCircle(cx + dx, cy + dy, r * 0.78f, strokePaint)
            textPaint.textSize = r * 0.78f
            textPaint.color = Color.argb(alpha, Color.red(info.third), Color.green(info.third), Color.blue(info.third))
            c.drawText(info.second, cx + dx, cy + dy + r * 0.27f, textPaint)
        }
    }

    private fun drawStick(c: Canvas, cx: Float, cy: Float, rad: Float, pos: PointF, alpha: Int, sel: Boolean) {
        setupPaints(false, alpha, sel)
        c.drawCircle(cx, cy, rad, fillPaint)
        c.drawCircle(cx, cy, rad, strokePaint)
        val kx = cx + pos.x * (rad * 0.52f)
        val ky = cy + pos.y * (rad * 0.52f)
        fillPaint.color = Color.argb((alpha * 0.85f).toInt(), 230, 240, 255)
        c.drawCircle(kx, ky, rad * 0.42f, fillPaint)
        c.drawCircle(kx, ky, rad * 0.42f, strokePaint)
    }

    private fun drawPill(c: Canvas, item: ControlItem, r: Float, alpha: Int, sel: Boolean) {
        val w = if (item.id == ControlId.L1 || item.id == ControlId.R1) r * 2.4f else r * 2.0f
        val h = r * 0.95f
        val pressed = pressedButtons.contains(item.id.retroId)
        val label = if (item.id == ControlId.EDIT && isEditMode) "LISTO ✓" else item.id.label
        val col = if (item.id == ControlId.EDIT) Color.CYAN else Color.WHITE
        setupPaints(pressed, alpha, sel, col)
        val rect = RectF(item.cx - w / 2f, item.cy - h / 2f, item.cx + w / 2f, item.cy + h / 2f)
        c.drawRoundRect(rect, h / 2f, h / 2f, fillPaint)
        c.drawRoundRect(rect, h / 2f, h / 2f, strokePaint)
        textPaint.textSize = h * 0.42f
        textPaint.color = Color.argb(alpha, Color.red(col), Color.green(col), Color.blue(col))
        c.drawText(label, item.cx, item.cy + h * 0.15f, textPaint)
    }

    override fun onTouchEvent(event: MotionEvent): Boolean {
        val baseUnit = min(width, height) * 0.065f
        val idx = event.actionIndex
        val pid = event.getPointerId(idx)

        if (isEditMode) {
            when (event.actionMasked) {
                MotionEvent.ACTION_DOWN -> {
                    val x = event.x; val y = event.y
                    val hit = items.lastOrNull {
                        if (it.id.isAnalog && !showAnalogs) false
                        else hypot(x - it.cx, y - it.cy) <= baseUnit * it.scale * 2.1f
                    }
                    if (hit != null) {
                        if (hit.id == ControlId.EDIT) {
                            isEditMode = false; selectedItem = null; saveLayout(); onEditToggle?.invoke(false); invalidate()
                        } else {
                            selectedItem = hit; draggingItem = hit; dragOffsetX = hit.cx - x; dragOffsetY = hit.cy - y
                            onItemSelected?.invoke(hit); invalidate()
