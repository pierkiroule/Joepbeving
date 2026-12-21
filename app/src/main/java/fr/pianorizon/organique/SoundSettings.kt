package fr.pianorizon.organique

import android.app.Activity
import android.app.AlertDialog
import android.content.Context
import android.widget.LinearLayout
import android.widget.RadioGroup
import android.widget.RadioButton
import android.widget.ScrollView
import android.widget.SeekBar
import android.widget.TextView
import android.view.View

object SoundSettings {
    const val DEFAULT=6571586
    fun sanitize(x:Int):Int = (x and 127).coerceIn(0,100) or
        (((x ushr 7) and 3).coerceAtMost(2) shl 7) or
        (((x ushr 9) and 127).coerceAtMost(100) shl 9) or
        (((x ushr 16) and 3).coerceAtMost(2) shl 16) or
        (((x ushr 18) and 127).coerceAtMost(100) shl 18) or
        (((x ushr 25) and 127).coerceAtMost(101) shl 25)
    fun read(c:Context)=sanitize(c.getSharedPreferences("sound",Context.MODE_PRIVATE).getInt("palette",DEFAULT))
    fun save(c:Context,code:Int){c.getSharedPreferences("sound",Context.MODE_PRIVATE).edit().putInt("palette",sanitize(code)).apply()}
    fun open(a:Activity,initial:Int,onClose:()->Unit={},change:(Int)->Unit){
        var value=sanitize(initial)
        val density=a.resources.displayMetrics.density
        val body=LinearLayout(a).apply { orientation=LinearLayout.VERTICAL;setPadding((20*density).toInt(),(8*density).toInt(),(20*density).toInt(),(12*density).toInt()) }
        fun set(bit:Int,mask:Int,v:Int){value=(value and (mask shl bit).inv()) or (v shl bit);change(value)}
        fun slider(title:String,bit:Int,depth:Boolean=false){
            val caption=TextView(a).apply{textSize=16f}
            val raw=(value ushr bit) and 127
            val bar=SeekBar(a).apply{max=100;progress=if(depth){if(raw==0)55 else raw-1}else raw}
            fun captionText(v:Int){caption.text="$title · $v %"}
            captionText(bar.progress)
            bar.setOnSeekBarChangeListener(object:SeekBar.OnSeekBarChangeListener{
                override fun onProgressChanged(s:SeekBar?,p:Int,user:Boolean){captionText(p);if(user)set(bit,127,if(depth)p+1 else p)}
                override fun onStartTrackingTouch(s:SeekBar?){}
                override fun onStopTrackingTouch(s:SeekBar?){}
            })
            body.addView(caption);body.addView(bar)
        }
        fun choice(title:String,bit:Int,labels:List<String>){
            body.addView(TextView(a).apply{text=title;textSize=16f;setPadding(0,(14*density).toInt(),0,0)})
            val group=RadioGroup(a).apply{orientation=RadioGroup.VERTICAL}
            val ids=labels.map{label->View.generateViewId().also{id->group.addView(RadioButton(a).apply{this.id=id;text=label})}}
            group.check(ids[(value ushr bit) and 3])
            group.setOnCheckedChangeListener{_,id->val i=ids.indexOf(id);if(i>=0)set(bit,3,i)}
            body.addView(group)
        }
        slider("Mécanique réelle",0)
        slider("Espace & profondeur",25,true)
        choice("Mouvement harmonique",7,listOf("Aucun","Particules · reflets d’octave","Arpège vivant · touches maintenues"))
        slider("Intensité du mouvement",9)
        choice("Grain organique (synthétisé)",16,listOf("Aucun","Vinyle doux","Brindilles"))
        slider("Intensité du grain",18)
        val scroll=ScrollView(a).apply{addView(body)}
        AlertDialog.Builder(a).setTitle("Matière & mouvement").setView(scroll)
            .setPositiveButton("Terminé",null)
            .setNeutralButton("Piano naturel"){_,_->change(DEFAULT)}
            .show().setOnDismissListener{onClose()}
    }
}
