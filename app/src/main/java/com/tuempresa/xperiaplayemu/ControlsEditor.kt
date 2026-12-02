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
import android.widget.Toast

class ControlsEditor(private val activity: Activity) {

    var isEditMode = false
        private set

    private val prefs = activity.getSharedPreferences("XperiaEmuPrefs", Context.MODE_PRIVATE)
    private val editPanel: LinearLayout = activity.findViewById(R.id.edit_panel)
    private val btnMenu: Button = activity.findViewById(R.id.btn_menu)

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
        val initialProgress = prefs.getInt("btn_scale", 30)
        applyScaleAndPositions(0.7f + (initialProgress / 100f), true)

        val seekLive = activity.findViewById<SeekBar>(R.id.seek_live_scale)
        val txtLive = activity.findViewById<TextView>(R.id.txt_live_scale)
        val btnReset = activity.findViewById<Button>(R.id.btn_reset_layout)

        seekLive.progress = initialProgress
        txtLive.text = "Tamaño: ${70 + initialProgress}%"

        seekLive.setOnSeekBarChangeListener(object : SeekBar.OnSeekBarChangeListener {
            override fun onProgressChanged(seekBar: SeekBar?, progress: Int, fromUser: Boolean) {
                txtLive.text = "Tamaño: ${70 + progress}%"
                applyScaleAndPositions(0.7f + (progress / 100f), false)
                prefs.edit().putInt("btn_scale", progress).apply()
            }
            override fun onStartTrackingTouch(seekBar: SeekBar?) {}
            override fun onStopTrackingTouch(seekBar: SeekBar?) {}
        })

        btnReset.setOnClickListener {
            val ed = prefs.edit()
            for (v in movableViews()) { ed.remove("pos_x_${v.id}"); ed.remove("pos_y_${v.id}") }
            ed.putInt("btn_scale", 30).apply()
            activity.recreate()
        }
    }

    fun applyScaleAndPositions(scale: Float, loadSavedPos: Boolean) {
        for (v in movableViews()) {
            v.scaleX = scale
            v.scaleY = scale
            if (loadSavedPos) {
                val sx = prefs.getFloat("pos_x_${v.id}", Float.NaN)
                val sy = prefs.getFloat("pos_y_${v.id}", Float.NaN)
                if (!sx.isNaN() && !sy.isNaN()) { v.x = sx; v.y = sy }
            }
        }
    }

    @SuppressLint("ClickableViewAccessibility")
    fun toggle(onFinishEdit: () -> Unit) {
        isEditMode = !isEditMode
        setGroupDrag(activity.findViewById(R.id.dpad_container), isEditMode)
        setGroupDrag(activity.findViewById(R.id.action_container), isEditMode)

        if (isEditMode) {
            editPanel.visibility = View.VISIBLE
            btnMenu.text = "LISTO ✓"
            btnMenu.setTextColor(Color.YELLOW)
            Toast.makeText(activity, "Arrastra cualquier botón o joystick por separado", Toast.LENGTH_SHORT).show()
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
                MotionEvent.ACTION_DOWN -> { dX = v.x - ev.rawX; dY = v.y - ev.rawY }
                MotionEvent.ACTION_MOVE -> { v.x = ev.rawX + dX; v.y = ev.rawY + dY }
                MotionEvent.ACTION_UP -> prefs.edit().putFloat("pos_x_${v.id}", v.x).putFloat("pos_y_${v.id}", v.y).apply()
            }
            true
        }
    }
}
