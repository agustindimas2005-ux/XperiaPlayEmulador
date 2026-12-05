package com.tuempresa.xperiaplayemu

import android.content.Context
import android.graphics.*
import android.util.AttributeSet
import android.view.MotionEvent
import android.view.View
import kotlin.math.*

class GamepadOverlayView @JvmOverloads constructor(context: Context, attrs: AttributeSet? = null) : View(context, attrs) {

    var onButtonEvent: ((Int, Boolean) -> Unit)? = null
    var onAnalogEvent: ((Int, Float, Float, Boolean) -> Unit)? = null
    var onMenuButtonClick: (() -> Unit)? = null
    var onXveeToggle: ((Boolean) -> Unit)? = null
    var xveeV2Enabled = false
        set(value) {
            field = value
            if (value) pressed.add(ControlId.XVEE_V2.retroId) else pressed.remove(ControlId.XVEE_V2.retroId)
            invalidate()
        }
    var onEditToggle: ((Boolean) -> Unit)? = null
    var onItemSelected: ((ControlItem) -> Unit)? = null

    var isEditMode = false
    var showAnalogs = true
    var globalAlpha = 0.75f
        set(v) { field = v; invalidate() }

    val items = mutableListOf<ControlItem>()
    var selectedItem: ControlItem? = null

    private val pressed = mutableSetOf<Int>()
    private val sticks = arrayOf(PointF(0f, 0f), PointF(0f, 0f))
    private val pointers = mutableMapOf<Int, Pair<ControlId, Int>>()
    private var dragItem: ControlItem? = null
    private var dragDX = 0f; private var dragDY = 0f; private var initDone = false
    private var editSnapshot: List<ControlItem>? = null

    override fun onSizeChanged(w: Int, h: Int, ow: Int, oh: Int) {
        super.onSizeChanged(w, h, ow, oh)
        if (!initDone && w > 0 && h > 0) { resetToDefaultPositions(w.toFloat(), h.toFloat(), true); initDone = true }
    }

    fun resetToDefaultPositions(w: Float = width.toFloat(), h: Float = height.toFloat(), loadSaved: Boolean = false) {
        val prefs = context.getSharedPreferences("XperiaEmuPrefs", Context.MODE_PRIVATE)
        val s = 0.7f + (prefs.getInt("btn_scale", 60) / 100f)
        val defs = listOf(
            ControlItem(ControlId.L1, w * 0.08f, h * 0.10f, s), ControlItem(ControlId.R1, w * 0.92f, h * 0.10f, s),
            ControlItem(ControlId.L2, w * 0.08f, h * 0.24f, s), ControlItem(ControlId.R2, w * 0.92f, h * 0.24f, s),
            ControlItem(ControlId.MENU, w * 0.50f, h * 0.08f, 1.0f),
            ControlItem(ControlId.DPAD, w * 0.13f, h * 0.58f, s), ControlItem(ControlId.ACTIONS, w * 0.87f, h * 0.58f, s),
            ControlItem(ControlId.STICK_L, w * 0.29f, h * 0.76f, s), ControlItem(ControlId.STICK_R, w * 0.71f, h * 0.76f, s),
            ControlItem(ControlId.SELECT, w * 0.405f, h * 0.92f, s),
            ControlItem(ControlId.XVEE_V2, w * 0.50f, h * 0.92f, 0.62f),
            ControlItem(ControlId.START, w * 0.595f, h * 0.92f, s)
        )
        items.clear()
        for (it in defs) {
            if (loadSaved) { it.cx = prefs.getFloat("gp_x_${it.id.name}", it.cx); it.cy = prefs.getFloat("gp_y_${it.id.name}", it.cy); it.scale = prefs.getFloat("gp_s_${it.id.name}", it.scale) }
            items.add(it)
        }
        invalidate()
    }

    fun startEditMode() {
        editSnapshot = items.map { it.copy() }
        isEditMode = true
        selectedItem = items.firstOrNull { it.id == ControlId.DPAD }
        selectedItem?.let { onItemSelected?.invoke(it) }
        onEditToggle?.invoke(true)
        invalidate()
    }

    fun acceptEditMode() {
        saveLayout()
        editSnapshot = null
        isEditMode = false
        selectedItem = null
        dragItem = null
        onEditToggle?.invoke(false)
        invalidate()
    }

    fun cancelEditMode() {
        val snapshot = editSnapshot
        if (snapshot != null) {
            items.clear()
            items.addAll(snapshot.map { it.copy() })
        }
        editSnapshot = null
        isEditMode = false
        selectedItem = null
        dragItem = null
        onEditToggle?.invoke(false)
        invalidate()
    }

    fun resetEditModeToDefaults() {
        resetToDefaultPositions(loadSaved = false)
        selectedItem = items.firstOrNull { it.id == ControlId.DPAD }
        selectedItem?.let { onItemSelected?.invoke(it) }
        invalidate()
    }

    fun saveLayout() {
        val ed = context.getSharedPreferences("XperiaEmuPrefs", Context.MODE_PRIVATE).edit()
        for (it in items) { ed.putFloat("gp_x_${it.id.name}", it.cx); ed.putFloat("gp_y_${it.id.name}", it.cy); ed.putFloat("gp_s_${it.id.name}", it.scale) }
        ed.apply()
    }

    override fun onDraw(c: Canvas) {
        val u = min(width, height) * 0.060f; val a = (globalAlpha * 255).toInt().coerceIn(30, 255)
        for (it in items) if (!(it.id.isAnalog && !showAnalogs)) GamepadRenderer.drawItem(c, it, u, a, isEditMode && selectedItem == it, isEditMode, pressed, sticks)
    }

    override fun onTouchEvent(ev: MotionEvent): Boolean {
        val u = min(width, height) * 0.060f; val idx = ev.actionIndex; val pid = ev.getPointerId(idx)
        if (isEditMode) {
            when (ev.actionMasked) {
                MotionEvent.ACTION_DOWN -> items.lastOrNull { !(it.id.isAnalog && !showAnalogs) && hypot(ev.x - it.cx, ev.y - it.cy) <= u * it.scale * 2.1f }?.let {
                    selectedItem = it; dragItem = it; dragDX = it.cx - ev.x; dragDY = it.cy - ev.y; onItemSelected?.invoke(it)
                    invalidate()
                }
                MotionEvent.ACTION_MOVE -> dragItem?.let { it.cx = (ev.x + dragDX).coerceIn(30f, width - 30f); it.cy = (ev.y + dragDY).coerceIn(30f, height - 30f); invalidate() }
                MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> { dragItem = null }
            }
            return true
        }
        when (ev.actionMasked) {
            MotionEvent.ACTION_DOWN, MotionEvent.ACTION_POINTER_DOWN -> downPtr(pid, ev.getX(idx), ev.getY(idx), u)
            MotionEvent.ACTION_MOVE -> for (i in 0 until ev.pointerCount) {
                val p = ev.getPointerId(i); val act = pointers[p] ?: continue
                if (act.first.isAnalog) moveStick(act.first.retroId, ev.getX(i), ev.getY(i), u)
                else if (act.first == ControlId.DPAD || act.first == ControlId.ACTIONS) slideBtns(p, act.first, ev.getX(i), ev.getY(i), u)
            }
            MotionEvent.ACTION_UP, MotionEvent.ACTION_POINTER_UP, MotionEvent.ACTION_CANCEL -> {
                val rem = pointers.remove(pid)
                if (rem != null) {
                    if (rem.first.isAnalog) { sticks[rem.first.retroId].set(0f, 0f); onAnalogEvent?.invoke(rem.first.retroId, 0f, 0f, false) }
                    else if (rem.second >= 0) { pressed.remove(rem.second); onButtonEvent?.invoke(rem.second, false) }
                }
            }
        }
        invalidate(); return true
    }

    private fun downPtr(pid: Int, x: Float, y: Float, u: Float) {
        for (it in items) {
            if (it.id.isAnalog && !showAnalogs) continue
            val r = u * it.scale
            if (it.id.isAnalog && hypot(x - it.cx, y - it.cy) <= r * 1.7f) { pointers[pid] = it.id to it.id.retroId; moveStick(it.id.retroId, x, y, u); return }
            if ((it.id == ControlId.DPAD || it.id == ControlId.ACTIONS) && hypot(x - it.cx, y - it.cy) <= r * 2.35f) { pointers[pid] = it.id to -1; slideBtns(pid, it.id, x, y, u); return }
            if (it.id.isPill && abs(x - it.cx) <= r * 1.25f && abs(y - it.cy) <= r * 0.70f) {
                when (it.id) {
                    ControlId.MENU -> onMenuButtonClick?.invoke()
                    ControlId.XVEE_V2 -> {
                        xveeV2Enabled = !xveeV2Enabled
                        onXveeToggle?.invoke(xveeV2Enabled)
                    }
                    else -> {
                        pointers[pid] = it.id to it.id.retroId
                        pressed.add(it.id.retroId)
                        onButtonEvent?.invoke(it.id.retroId, true)
                    }
                }
                return
            }
        }
    }

    private fun slideBtns(pid: Int, grp: ControlId, x: Float, y: Float, u: Float) {
        val it = items.first { g -> g.id == grp }; val d = u * it.scale * 1.42f; val prev = pointers[pid]?.second ?: -1
        val pts = if (grp == ControlId.DPAD) listOf(4 to (it.cx to it.cy - d), 5 to (it.cx to it.cy + d), 6 to (it.cx - d to it.cy), 7 to (it.cx + d to it.cy))
                  else listOf(9 to (it.cx to it.cy - d), 8 to (it.cx + d to it.cy), 0 to (it.cx to it.cy + d), 1 to (it.cx - d to it.cy))
        val nk = pts.minByOrNull { hypot(x - it.second.first, y - it.second.second) }?.first ?: -1
        if (prev != nk) { if (prev >= 0) { pressed.remove(prev); onButtonEvent?.invoke(prev, false) }; if (nk >= 0) { pressed.add(nk); onButtonEvent?.invoke(nk, true) }; pointers[pid] = grp to nk }
    }

    private fun moveStick(id: Int, x: Float, y: Float, u: Float) {
        val it = items.first { g -> g.id.retroId == id && g.id.isAnalog }; val maxD = u * it.scale * 1.1f
        val dx = x - it.cx; val dy = y - it.cy; val d = hypot(dx, dy)
        val nx = if (d > maxD) cos(atan2(dy, dx)) else (dx / maxD).coerceIn(-1f, 1f)
        val ny = if (d > maxD) sin(atan2(dy, dx)) else (dy / maxD).coerceIn(-1f, 1f)
        sticks[id].set(nx, ny); onAnalogEvent?.invoke(id, nx, ny, true)
    }
}
