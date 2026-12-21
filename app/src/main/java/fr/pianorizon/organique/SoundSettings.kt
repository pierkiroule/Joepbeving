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
    const val DEFAULT_TONE=825650
    const val DEFAULT_AMBIENCE=0
    fun sanitize(x:Int):Int = (x and 127).coerceIn(0,100) or
        (((x ushr 7) and 3).coerceAtMost(2) shl 7) or
        (((x ushr 9) and 127).coerceAtMost(100) shl 9) or
        (((x ushr 16) and 3) shl 16) or
        (((x ushr 18) and 127).coerceAtMost(100) shl 18) or
        (((x ushr 25) and 127).coerceAtMost(101) shl 25)
    fun read(c:Context)=sanitize(c.getSharedPreferences("sound",Context.MODE_PRIVATE).getInt("palette",DEFAULT))
    fun save(c:Context,code:Int){c.getSharedPreferences("sound",Context.MODE_PRIVATE).edit().putInt("palette",sanitize(code)).apply()}
    fun sanitizeTone(x:Int)= (x and 127).coerceAtMost(100) or (((x ushr 7) and 127).coerceAtMost(100) shl 7) or (((x ushr 14) and 127).coerceAtMost(100) shl 14)
    fun sanitizeAmbience(x:Int)= (x and 127).coerceIn(0,100) or
        (((x ushr 7) and 127).coerceIn(0,100) shl 7) or
        (((x ushr 14) and 127).coerceIn(0,100) shl 14)
    fun readAmbience(c:Context)=sanitizeAmbience(c.getSharedPreferences("sound",Context.MODE_PRIVATE).getInt("ambience",DEFAULT_AMBIENCE))
    fun saveAmbience(c:Context,code:Int){c.getSharedPreferences("sound",Context.MODE_PRIVATE).edit().putInt("ambience",sanitizeAmbience(code)).apply()}
    fun readTone(c:Context)=sanitizeTone(c.getSharedPreferences("sound",Context.MODE_PRIVATE).getInt("tone",DEFAULT_TONE))
    fun saveTone(c:Context,code:Int){c.getSharedPreferences("sound",Context.MODE_PRIVATE).edit().putInt("tone",sanitizeTone(code)).apply()}
    fun open(a:Activity,initial:Int,initialTone:Int,initialAmbience:Int=DEFAULT_AMBIENCE,onClose:()->Unit={},change:(Int,Int,Int)->Unit){
        var value=sanitize(initial)
        var tone=sanitizeTone(initialTone)
        var amb= sanitizeAmbience(initialAmbience)
        val density=a.resources.displayMetrics.density
        val body=LinearLayout(a).apply { orientation=LinearLayout.VERTICAL;setPadding((20*density).toInt(),(8*density).toInt(),(20*density).toInt(),(12*density).toInt()) }
        fun set(bit:Int,mask:Int,v:Int,isTone:Boolean=false,isAmb:Boolean=false){
            when{
                isTone->tone=(tone and (mask shl bit).inv()) or (v shl bit)
                isAmb->amb=(amb and (mask shl bit).inv()) or (v shl bit)
                else->value=(value and (mask shl bit).inv()) or (v shl bit)
            }
            change(value,tone,amb)
        }
        fun slider(title:String,bit:Int,depth:Boolean=false,isTone:Boolean=false,pitch:Boolean=false,isAmb:Boolean=false){
            val caption=TextView(a).apply{textSize=16f}
            val raw=((if(isTone)tone else if(isAmb)amb else value) ushr bit) and 127
            val bar=SeekBar(a).apply{max=100;progress=if(depth){if(raw==0)55 else raw-1}else raw}
            fun captionText(v:Int){caption.text=if(pitch)String.format(java.util.Locale.FRANCE,"%s · %+.1f demi-tons",title,(v-50)*.08f) else "$title · $v %"}
            captionText(bar.progress)
            bar.setOnSeekBarChangeListener(object:SeekBar.OnSeekBarChangeListener{
                override fun onProgressChanged(s:SeekBar?,p:Int,user:Boolean){captionText(p);if(user)set(bit,127,if(depth)p+1 else p,isTone,isAmb)}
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
        slider("Feutré",0,isTone=true)
        slider("Espace & profondeur",25,true)
        body.addView(TextView(a).apply{text="Mécanique";textSize=18f;setPadding(0,(16*density).toInt(),0,0)})
        slider("Présence des gestes",0)
        slider("Distribution stéréo",7,isTone=true)
        slider("Hauteur des bruits",14,isTone=true,pitch=true)
        body.addView(TextView(a).apply{text="Effets de particules";textSize=18f;setPadding(0,(16*density).toInt(),0,0)})
        choice("Particules harmoniques",7,listOf("Aucune","Reflets d’octave","Arpège vivant · touches maintenues"))
        slider("Intensité harmonique",9)
        choice("Grains organiques (synthétisés)",16,listOf("Aucun","Vinyle doux","Brindilles","Braises"))
        slider("Présence du grain",18)
        body.addView(TextView(a).apply{text="Ambiances (synthétisées, continues)";textSize=18f;setPadding(0,(16*density).toInt(),0,0)})
        slider("Vinyle",0,isAmb=true)
        slider("Feu de cheminée",7,isAmb=true)
        slider("Pluie",14,isAmb=true)
        val scroll=ScrollView(a).apply{addView(body)}
        AlertDialog.Builder(a).setTitle("Matière & mouvement").setView(scroll)
            .setPositiveButton("Terminé",null)
            .setNeutralButton("Piano naturel"){_,_->change(DEFAULT,DEFAULT_TONE,DEFAULT_AMBIENCE)}
            .show().setOnDismissListener{onClose()}
    }
}
