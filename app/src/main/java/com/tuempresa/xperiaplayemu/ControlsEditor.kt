package com.tuempresa.xperiaplayemu

import android.annotation.SuppressLint
import android.app.Activity
import android.content.Context
import android.graphics.Color
import android.view.MotionEvent
import android.view.View
import android.widget.Button
import android.widget.LinearLayout
import android.widget.SeekBar
import android.widget.TextView

class ControlsEditor(private val activity: Activity) {

    var isEditMode = false
        private set

    private val prefs = activity.getSharedPreferences("XperiaEmuPrefs", Context.MODE_PRIVATE)
    private val editPanel: LinearLayout = activity.findViewById(R.id.edit_panel)
    private val btnMenu: Button = activity.findViewById(R.id.btn_menu)
    private val txtLive: TextView = activity.findViewById(R.id.txt_live_scale)
    private val seekLive: SeekBar = activity.findViewById(R.id.seek_live_scale)
    private var selectedTarget: View? = null

    fun movableViews(): List<View> = listOf(
        activity.findViewById(R.id.dpad_container),
        activity.findViewById(R.id.action_container),
        activity.findViewById(R.id.touchpad_left),
        activity.findViewById(R.id.touchpad_right),
        activity.findViewById(R.id.btn_l),
        activity.findViewById(R.id.btn_r),
        activity.findViewById(R.id.center_bar)
    )

    fun setup() {
        val defaultProg = prefs.getInt("btn_scale", 30)
        for (v in movableViews()) {
            val itemProg = prefs.getInt("scale_${v.id}", defaultProg)
            val sc = 0.7f + (itemProg / 100f)
            v.scaleX = sc; v.scaleY = sc
            val sx = prefs.getFloat("pos_x_${v.id}", Float.NaN)
            val sy = prefs.getFloat("pos_y_${v.id}", Float.NaN)
            if (!sx.isNaN() && !sy.isNaN()) { v.x = sx; v.y = sy }
        }

        seekLive.setOnSeekBarChangeListener(object : SeekBar.OnSeekBarChangeListener {
            override fun onProgressChanged(sb: SeekBar?, progress: Int, fromUser: Boolean) {
                if (!fromUser) return
                val target = selectedTarget
                if (target != null) {
                    val sc = 0.7f + (progress / 100f)
                    target.scaleX = sc; target.scaleY = sc
                    prefs.edit().putInt("scale_${target.id}", progress).apply()
                    txtLive.text = "Tamaño pieza: ${70 + progress}%"
                } else {
                    for (v in movableViews()) {
                        val sc = 0.7f + (progress / 100f)
                        v.scaleX = sc; v.scaleY = sc
                        prefs.edit().putInt("scale_${v.id}", progress).apply()
                    }
                    txtLive.text = "Tamaño todos: ${70 + progress}%"
                }
            }
            override fun onStartTrackingTouch(sb: SeekBar?) {}
            override fun onStopTrackingTouch(sb: SeekBar?) {}
        })

        activity.findViewById<Button>(R.id.btn_reset_layout).setOnClickListener {
            val ed = prefs.edit()
            for (v in movableViews()) {
                ed.remove("pos_x_${v.id}"); ed.remove("pos_y_${v.id}"); ed.remove("scale_${v.id}")
            }
            ed.putInt("btn_scale", 30).apply()
            activity.recreate()
        }
    }

    fun selectControlForEdit(target: View) {
        selectedTarget = target
        val prog = prefs.getInt("scale_${target.id}", prefs.getInt("btn_scale", 30))
        seekLive.progress = prog
        txtLive.text = "Tamaño pieza: ${70 + prog}%"
    }

    @SuppressLint("ClickableViewAccessibility")
    fun toggle(onFinishEdit: () -> Unit) {
        isEditMode = !isEditMode
        selectedTarget = null
        setGroupDrag(activity.findViewById(R.id.dpad_container), isEditMode)
        setGroupDrag(activity.findViewById(R.id.action_container), isEditMode)

        if (isEditMode) {
            editPanel.visibility = View.VISIBLE
            txtLive.text = "Toca un control para ajustar"
            btnMenu.text = "GUARDAR ✓"
            btnMenu.setTextColor(Color.YELLOW)
        } else {
            editPanel.visibility = View.GONE
            btnMenu.text = "EDITAR PAD"
            btnMenu.setTextColor(Color.parseColor("#00CCFF"))
            onFinishEdit()
        }
    }

    @SuppressLint("ClickableViewAccessibility")
    private fun setGroupDrag(target: View, enable: Boolean) {
        if (!enable) { target.setOnTouchListener(null); return }
        var dX = 0f; var dY = 0f
        target.setOnTouchListener { v, ev ->
            when (ev.action) {
                MotionEvent.ACTION_DOWN -> { selectControlForEdit(v); dX = v.x - ev.rawX; dY = v.y - ev.rawY }
                MotionEvent.ACTION_MOVE -> { v.x = ev.rawX + dX; v.y = ev.rawY + dY }
                MotionEvent.ACTION_UP -> prefs.edit().putFloat("pos_x_${v.id}", v.x).putFloat("pos_y_${v.id}", v.y).apply()
            }
            true
        }
    }
}
