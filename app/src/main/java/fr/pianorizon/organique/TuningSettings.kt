package fr.pianorizon.organique

import android.app.Activity
import android.app.AlertDialog
import android.content.Context
import android.widget.Button
import android.widget.LinearLayout
import android.widget.SeekBar
import android.widget.TextView

object TuningSettings {
    fun read(c:Context)=c.getSharedPreferences("sound",Context.MODE_PRIVATE).getInt("tuningHz",432).coerceIn(415,455)
    fun save(c:Context,hz:Int){c.getSharedPreferences("sound",Context.MODE_PRIVATE).edit().putInt("tuningHz",hz.coerceIn(415,455)).apply()}
    fun open(a:Activity,initial:Int,apply:(Int)->Unit){
        val dp=a.resources.displayMetrics.density
        val body=LinearLayout(a).apply{orientation=LinearLayout.VERTICAL;setPadding((20*dp).toInt(),(12*dp).toInt(),(20*dp).toInt(),0)}
        val value=TextView(a).apply{textSize=24f}
        val slider=SeekBar(a).apply{max=40;progress=initial.coerceIn(415,455)-415}
        fun refresh(){value.text="La · ${415+slider.progress} Hz"}
        refresh();body.addView(value);body.addView(slider)
        slider.setOnSeekBarChangeListener(object:SeekBar.OnSeekBarChangeListener{
            override fun onProgressChanged(s:SeekBar?,p:Int,user:Boolean){refresh()}
            override fun onStartTrackingTouch(s:SeekBar?){}
            override fun onStopTrackingTouch(s:SeekBar?){}
        })
        val row=LinearLayout(a).apply{orientation=LinearLayout.HORIZONTAL}
        for(hz in listOf(432,440))row.addView(Button(a).apply{text="$hz Hz";setOnClickListener{slider.progress=hz-415}},LinearLayout.LayoutParams(0,-2,1f))
        body.addView(row)
        body.addView(TextView(a).apply{text="432 Hz : plus bas. 440 Hz : diapason courant. Seul le moteur O•° est réaccordé."})
        AlertDialog.Builder(a).setTitle("Diapason du piano").setView(body)
            .setPositiveButton("Appliquer"){_,_->apply(415+slider.progress)}
            .setNegativeButton("Annuler",null).show()
    }
}
