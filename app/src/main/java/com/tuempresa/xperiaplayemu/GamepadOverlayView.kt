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

    override fun onSizeChanged(w: Int, h: Int, ow: Int, oh: Int) {
        super.onSizeChanged(w, h, ow, oh)
        if (!initDone && w > 0 && h > 0) { resetToDefaultPositions(w.toFloat(), h.toFloat(), true); initDone = true }
    }

    fun resetToDefaultPositions(w: Float = width.toFloat(), h: Float = height.toFloat(), loadSaved: Boolean = false) {
        val prefs = context.getSharedPreferences("XperiaEmuPrefs", Context.MODE_PRIVATE)
        val s = 0.7f + (prefs.getInt("btn_scale", 30) / 100f)
        val defs = listOf(
            ControlItem(ControlId.L1, w * 0.08f, h * 0.11f, s), ControlItem(ControlId.R1, w * 0.92f, h * 0.11f, s),
            ControlItem(ControlId.DPAD, w * 0.13f, h * 0.56f, s), ControlItem(ControlId.ACTIONS, w * 0.87f, h * 0.56f, s),
            ControlItem(ControlId.STICK_L, w * 0.29f, h * 0.76f, s), ControlItem(ControlId.STICK_R, w * 0.71f, h * 0.76f, s),
            ControlItem(ControlId.SELECT, w * 0.41f, h * 0.91f, s), ControlItem(ControlId.EDIT, w * 0.50f, h * 0.91f, s),
            ControlItem(ControlId.START, w * 0.59f, h * 0.91f, s)
        )
        items.clear()
        for (it in defs) {
            if (loadSaved) { it.cx = prefs.getFloat("gp_x_${it.id.name}", it.cx); it.cy = prefs.getFloat("gp_y_${it.id.name}", it.cy); it.scale = prefs.getFloat("gp_s_${it.id.name}", it.scale) }
            items.add(it)
        }
        invalidate()
    }

    fun saveLayout() {
        val ed = context.getSharedPreferences("XperiaEmuPrefs", Context.MODE_PRIVATE).edit()
        for (it in items) { ed.putFloat("gp_x_${it.id.name}", it.cx); ed.putFloat("gp_y_${it.id.name}", it.cy); ed.putFloat("gp_s_${it.id.name}", it.scale) }
        ed.apply()
    }

    override fun onDraw(c: Canvas) {
        val u = min(width, height) * 0.065f; val a = (globalAlpha * 255).toInt().coerceIn(30, 255)
        for (it in items) if (!(it.id.isAnalog && !showAnalogs)) GamepadRenderer.drawItem(c, it, u, a, isEditMode && selectedItem == it, isEditMode, pressed, sticks)
    }

    override fun onTouchEvent(ev: MotionEvent): Boolean {
        val u = min(width, height) * 0.065f; val idx = ev.actionIndex; val pid = ev.getPointerId(idx)
        if (isEditMode) {
            when (ev.actionMasked) {
                MotionEvent.ACTION_DOWN -> {
                    items.lastOrNull { !(it.id.isAnalog && !showAnalogs) && hypot(ev.x - it.cx, ev.y - it.cy) <= u * it.scale * 2.1f }?.let {
                        if (it.id == ControlId.EDIT) { isEditMode = false; selectedItem = null; saveLayout(); onEditToggle?.invoke(false) }
                        else { selectedItem = it; dragItem = it; dragDX = it.cx - ev.x; dragDY = it.cy - ev.y; onItemSelected?.invoke(it) }
                        invalidate()
                    }
                }
                MotionEvent.ACTION_MOVE -> {
                    dragItem?.let { it.cx = (ev.x + dragDX).coerceIn(30f, width - 30f); it.cy = (ev.y + dragDY).coerceIn(30f, height - 30f); invalidate() }
                }
                MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> {
                    if (dragItem != null) { saveLayout(); dragItem = null }
                }
            }
            return true
        }
        when (ev.actionMasked) {
            MotionEvent.ACTION_DOWN, MotionEvent.ACTION_POINTER_DOWN -> downPtr(pid, ev.getX(idx), ev.getY(idx), u)
            MotionEvent.ACTION_MOVE -> {
                for (i in 0 until ev.pointerCount) {
                    val p = ev.getPointerId(i); val act = pointers[p] ?: continue
                    if (act.first.isAnalog) moveStick(act.first.retroId, ev.getX(i), ev.getY(i), u)
                    else if (act.first == ControlId.DPAD || act.first == ControlId.ACTIONS) slideBtns(p, act.first, ev.getX(i), ev.getY(i), u)
                }
            }
            MotionEvent.ACTION_UP, MotionEvent.ACTION_POINTER_UP, MotionEvent.ACTION_CANCEL -> {
                val removed = pointers.remove(pid)
                if (removed != null) {
                    if (removed.first.isAnalog) { sticks[removed.first.retroId].set(0f, 0f); onAnalogEvent?.invoke(removed.first.retroId, 0f, 0f, false) }
                    else if (removed.second >= 0) { pressed.remove(removed.second); onButtonEvent?.invoke(removed.second, false) }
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
            if (it.id == ControlId.DPAD && hypot(x - it.cx, y - it.cy) <= r * 2.3f) { pointers[pid] = it.id to -1; slideBtns(pid, it.id, x, y, u); return }
            if (it.id == ControlId.ACTIONS && hypot(x - it.cx, y - it.cy) <= r * 2.4f) { pointers[pid] = it.id to -1; slideBtns(pid, it.id, x, y, u); return }
            if (it.id.isPill && abs(x - it.cx) <= r * 1.3f && abs(y - it.cy) <= r * 0.75f) {
                if (it.id == ControlId.EDIT) {
                    isEditMode = true; selectedItem = items.firstOrNull { g -> g.id == ControlId.DPAD }
                    selectedItem?.let { g -> onItemSelected?.invoke(g) }; onEditToggle?.invoke(true)
                } else {
                    pointers[pid] = it.id to it.id.retroId; pressed.add(it.id.retroId); onButtonEvent?.invoke(it.id.retroId, true)
                }
                return
            }
        }
    }

    private fun slideBtns(pid: Int, grp: ControlId, x: Float, y: Float, u: Float) {
        val it = items.first { g -> g.id == grp }; val d = u * it.scale * (if (grp == ControlId.DPAD) 1.35f else 1.45f)
        val prev = pointers[pid]?.second ?: -1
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
