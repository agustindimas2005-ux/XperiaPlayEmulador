package com.tuempresa.xperiaplayemu

import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.util.AttributeSet
import android.view.MotionEvent
import android.view.View
import kotlin.math.atan2
import kotlin.math.cos
import kotlin.math.hypot
import kotlin.math.sin

class AnalogStickView @JvmOverloads constructor(
    context: Context, attrs: AttributeSet? = null
) : View(context, attrs) {

    var onMoveListener: ((nx: Float, ny: Float, active: Boolean) -> Unit)? = null
    var isSelectedForEdit = false
        set(value) { field = value; invalidate() }

    private var knobX = 0f
    private var knobY = 0f
    private var isTouching = false

    private val basePaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        color = Color.parseColor("#44101C30")
        style = Paint.Style.FILL
    }
    private val ringPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        color = Color.parseColor("#9900CCFF")
        style = Paint.Style.STROKE
        strokeWidth = 4f
    }
    private val guidePaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        color = Color.parseColor("#44FFFFFF")
        strokeWidth = 2f
    }
    private val knobPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        color = Color.parseColor("#CC00AAFF")
        style = Paint.Style.FILL
    }
    private val knobBorder = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        color = Color.WHITE
        style = Paint.Style.STROKE
        strokeWidth = 3f
    }

    override fun onDraw(canvas: Canvas) {
        val cx = width / 2f
        val cy = height / 2f
        val radius = (width.coerceAtMost(height) / 2f) - 6f

        ringPaint.color = if (isSelectedForEdit) Color.YELLOW else Color.parseColor("#9900CCFF")
        canvas.drawCircle(cx, cy, radius, basePaint)
        canvas.drawCircle(cx, cy, radius, ringPaint)

        // Guías centrales
        canvas.drawLine(cx - radius * 0.6f, cy, cx + radius * 0.6f, cy, guidePaint)
        canvas.drawLine(cx, cy - radius * 0.6f, cx, cy + radius * 0.6f, guidePaint)

        // Palanca móvil
        val kx = cx + knobX * (radius * 0.55f)
        val ky = cy + knobY * (radius * 0.55f)
        val knobR = radius * 0.38f
        canvas.drawCircle(kx, ky, knobR, knobPaint)
        canvas.drawCircle(kx, ky, knobR, knobBorder)
    }

    override fun onTouchEvent(event: MotionEvent): Boolean {
        val cx = width / 2f
        val cy = height / 2f
        val maxDist = (width.coerceAtMost(height) / 2f) * 0.65f

        when (event.action) {
            MotionEvent.ACTION_DOWN, MotionEvent.ACTION_MOVE -> {
                isTouching = true
                val dx = event.x - cx
                val dy = event.y - cy
                val dist = hypot(dx, dy)
                if (dist > maxDist) {
                    val angle = atan2(dy, dx)
                    knobX = cos(angle)
                    knobY = sin(angle)
                } else {
                    knobX = (dx / maxDist).coerceIn(-1f, 1f)
                    knobY = (dy / maxDist).coerceIn(-1f, 1f)
                }
                invalidate()
                onMoveListener?.invoke(knobX, knobY, true)
            }
            MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> {
                isTouching = false
                knobX = 0f
                knobY = 0f
                invalidate()
                onMoveListener?.invoke(0f, 0f, false)
            }
        }
        return true
    }
}
