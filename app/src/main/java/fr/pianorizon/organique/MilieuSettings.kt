package fr.pianorizon.organique

import android.Manifest
import android.app.Activity
import android.app.AlertDialog
import android.content.Context
import android.content.pm.PackageManager
import android.media.AudioFormat
import android.media.AudioRecord
import android.media.MediaRecorder
import android.os.Handler
import android.os.Looper
import android.view.Gravity
import android.widget.Toast
import android.util.AtomicFile
import android.widget.Button
import android.widget.CheckBox
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.SeekBar
import android.widget.TextView
import java.io.File
import java.nio.ByteBuffer
import java.nio.ByteOrder
import kotlin.math.*

object MilieuSettings {
    const val DEFAULT=(54 shl 5) or (45 shl 12) or (45 shl 19)
    const val PERSONAL=16
    const val MAX_BYTES=400_000
    private const val RATE=16_000
    fun sanitize(x:Int)= (x and 31) or
        (((x ushr 5) and 127).coerceAtMost(100) shl 5) or
        (((x ushr 12) and 127).coerceAtMost(100) shl 12) or
        (((x ushr 19) and 127).coerceAtMost(100) shl 19)
    fun read(c:Context)=sanitize(c.getSharedPreferences("sound",Context.MODE_PRIVATE).getInt("milieu",DEFAULT))
    fun save(c:Context,code:Int){c.getSharedPreferences("sound",Context.MODE_PRIVATE).edit().putInt("milieu",sanitize(code)).apply()}
    private fun file(c:Context)=AtomicFile(File(c.filesDir,"milieu-personal.bin"))
    fun load(c:Context):ByteArray=runCatching{file(c).readFully().takeIf{valid(it)}?:ByteArray(0)}.getOrDefault(ByteArray(0))
    fun savePersonal(c:Context,b:ByteArray){
        require(valid(b))
        if(b.isEmpty()){file(c).delete();return}
        val f=file(c);val stream=f.startWrite()
        try{stream.write(b);f.finishWrite(stream)}catch(e:Exception){f.failWrite(stream);throw e}
    }
    fun count(b:ByteArray)=if(b.size>=8&&valid(b))ByteBuffer.wrap(b,4,4).order(ByteOrder.LITTLE_ENDIAN).int else 0
    fun valid(b:ByteArray):Boolean{
        if(b.isEmpty())return true
        if(b.size !in 8..MAX_BYTES)return false
        val buf=ByteBuffer.wrap(b).order(ByteOrder.LITTLE_ENDIAN)
        if(buf.int!=0x3147564d)return false // MVG1
        val n=buf.int;if(n !in 1..12)return false
        repeat(n){
            if(buf.remaining()<8||buf.int!=4)return false
            val len=buf.int;if(len !in 480..16000||len>buf.remaining()/2)return false
            buf.position(buf.position()+len*2)
        }
        return !buf.hasRemaining()
    }
    fun open(a:Activity,initial:Int,personal:ByteArray,change:(Int)->Unit,capture:(()->Unit)?=null,clear:(()->Unit)?=null,
             audition:((Int,Int)->Boolean)?=null,stopAudition:(()->Unit)?=null,beforeAudition:(()->Unit)?=null):AlertDialog {
        val factory=runCatching{a.assets.open("milieu.bin").use{GrainBank.decode(it.readBytes(),false)}}.getOrDefault(emptyList())
        val families=(factory+GrainBank.decode(personal,true)).groupBy{it.family}
        val studioPlayer=GrainAudition()
        val previewUi=Handler(Looper.getMainLooper())
        var previewDialog:AlertDialog?=null
        fun stopListening(){previewUi.removeCallbacksAndMessages(null);stopAudition?.invoke();studioPlayer.stop()}
        fun listen(family:Int,index:Int):Boolean{
            val grain=families[family]?.getOrNull(index)?:return false
            beforeAudition?.invoke()
            val ok=audition?.invoke(family,index)?:studioPlayer.play(grain)
            if(!ok)Toast.makeText(a,"Préécoute audio indisponible.",Toast.LENGTH_SHORT).show()
            return ok
        }
        fun openGrains(family:Int,title:String){
            stopListening()
            val grains=families[family].orEmpty();if(grains.isEmpty())return
            val d=a.resources.displayMetrics.density
            val content=LinearLayout(a).apply{orientation=LinearLayout.VERTICAL;setPadding((20*d).toInt(),(8*d).toInt(),(20*d).toInt(),(8*d).toInt())}
            val caption=TextView(a).apply{text="Écoute brute · sans résonance ni piano";textSize=14f}
            content.addView(caption)
            fun playAt(index:Int,sequence:Boolean){
                if(index>=grains.size||previewDialog?.isShowing!=true){caption.text="Écoute terminée.";return}
                caption.text="Grain ${index+1} / ${grains.size} · ${grains[index].durationMs} ms"
                if(listen(family,index)&&sequence)previewUi.postDelayed({playAt(index+1,true)},grains[index].durationMs+230L)
            }
            content.addView(Button(a).apply{text="▶ Écouter la famille";isAllCaps=false;setOnClickListener{stopListening();playAt(0,true)}})
            grains.forEachIndexed{index,g->
                content.addView(Button(a).apply{text="▶ Grain ${index+1} · ${g.durationMs} ms";isAllCaps=false;setOnClickListener{stopListening();playAt(index,false)}})
            }
            val child=AlertDialog.Builder(a).setTitle(title).setView(ScrollView(a).apply{addView(content)})
                .setPositiveButton("Fermer",null).setNeutralButton("Arrêter",null).create()
            previewDialog=child
            child.setOnDismissListener{stopListening();previewDialog=null}
            child.show()
            child.getButton(AlertDialog.BUTTON_NEUTRAL).setOnClickListener{stopListening();caption.text="Écoute arrêtée."}
        }
        var code=sanitize(initial)
        val d=a.resources.displayMetrics.density
        val body=LinearLayout(a).apply{orientation=LinearLayout.VERTICAL;setPadding((20*d).toInt(),(8*d).toInt(),(20*d).toInt(),(12*d).toInt())}
        fun text(s:String){body.addView(TextView(a).apply{text=s;textSize=15f})}
        text("Avec quelles matières veux-tu résonner ?")
        val n=count(personal)
        val labels=listOf("Fibres · pas & forêt","Animal · oiseaux & cigales","Eau · pluie & rivière","Feu · craquements","Mes cueillettes · $n grains")
        labels.forEachIndexed{i,title->
            val row=LinearLayout(a).apply{orientation=LinearLayout.HORIZONTAL;gravity=Gravity.CENTER_VERTICAL}
            row.addView(CheckBox(a).apply{
                text=title;isChecked=(code and (1 shl i))!=0
                isEnabled=i!=4||n>0
                setOnCheckedChangeListener{_,checked->
                    code=if(checked)code or (1 shl i) else code and (1 shl i).inv();change(code)
                }
            },LinearLayout.LayoutParams(0,-2,1f))
            row.addView(Button(a).apply{
                text="▶";contentDescription="Préécouter $title";isAllCaps=false
                minimumWidth=0;minWidth=0;isEnabled=families[i].orEmpty().isNotEmpty()
                setOnClickListener{openGrains(i,title)}
            },LinearLayout.LayoutParams((48*d).toInt(),-2))
            body.addView(row)
        }
        fun slider(title:String,bit:Int){
            val label=TextView(a).apply{textSize=16f}
            val s=SeekBar(a).apply{max=100;progress=(code ushr bit) and 127}
            label.text="$title · ${s.progress} %";body.addView(label);body.addView(s)
            s.setOnSeekBarChangeListener(object:SeekBar.OnSeekBarChangeListener{
                override fun onProgressChanged(bar:SeekBar?,p:Int,user:Boolean){
                    label.text="$title · $p %";if(user){code=(code and (127 shl bit).inv()) or (p shl bit);change(code)}
                }
                override fun onStartTrackingTouch(bar:SeekBar?){}
                override fun onStopTrackingTouch(bar:SeekBar?){}
            })
        }
        slider("Présence",5);slider("Vitalité",12);slider("Résonance",19)
        text("▶ Préécoute les grains, puis joue pour entendre leurs réponses au piano.")
        val dialog=AlertDialog.Builder(a).setTitle("Milieu vivant •°").setView(ScrollView(a).apply{addView(body)})
            .setPositiveButton("Terminé",null).setNeutralButton("Silence"){_,_->change(code and 31.inv())}.create()
        if(capture!=null)body.addView(Button(a).apply{text="Cueillir · 5 secondes";isAllCaps=false;setOnClickListener{dialog.dismiss();capture.invoke()}})
        if(n>0&&clear!=null)body.addView(Button(a).apply{text="Effacer ma cueillette";isAllCaps=false;setOnClickListener{
            AlertDialog.Builder(a).setMessage("Effacer les grains personnels de la palette ? Les prises Studio enregistrées les conservent.").setNegativeButton("Annuler",null).setPositiveButton("Effacer"){_,_->dialog.dismiss();clear.invoke()}.show()
        }})
        dialog.setOnDismissListener{previewDialog?.dismiss();stopListening()}
        dialog.show()
        return dialog
    }

    /** The raw recording stays in RAM; return only distinct 260–360 ms grains. */
    fun extract(raw:ShortArray):ByteArray {
        if(raw.size<RATE/2)return ByteArray(0)
        val signal=FloatArray(raw.size)
        var low=0f
        for(i in raw.indices){val x=raw[i]/32768f;low+=.042f*(x-low);signal[i]=x-low}
        val size=RATE*3/10;val stride=size/4
        data class Candidate(val start:Int,val score:Double)
        val candidates=ArrayList<Candidate>()
        for(i in 0..(signal.size-size) step stride){
            var ss=0.0;var peak=0f
            for(j in i until i+size){val v=signal[j];ss+=v*v;peak=max(peak,abs(v))}
            val rms=sqrt(ss/size)
            if(rms>.0015&&peak>.004)candidates.add(Candidate(i,rms*(.5+min(5.0,peak/(rms+1e-8)))))
        }
        val picks=ArrayList<Int>()
        for(c in candidates.sortedByDescending{it.score}){
            if(picks.all{abs(it-c.start)>=size})picks.add(c.start)
            if(picks.size>=8)break
        }
        if(picks.isEmpty())return ByteArray(0)
        val out=ByteBuffer.allocate(8+picks.size*(8+size*2)).order(ByteOrder.LITTLE_ENDIAN)
        out.putInt(0x3147564d);out.putInt(picks.size)
        for(i in picks.sorted()){
            var mean=0.0;for(j in i until i+size)mean+=signal[j];mean/=size
            var ss=0.0;var peak=0.0
            for(j in i until i+size){val v=signal[j]-mean;ss+=v*v;peak=max(peak,abs(v))}
            val gain=min(.16/sqrt(ss/size).coerceAtLeast(.0001),.85/peak.coerceAtLeast(.0001))
            out.putInt(4);out.putInt(size)
            for(j in 0 until size){
                val edge=min(1.0,min(j,size-1-j)/(RATE*.018))
                out.putShort(((signal[i+j]-mean)*gain*edge*edge*32767).roundToInt().coerceIn(-32768,32767).toShort())
            }
        }
        return out.array()
    }
    /** Called on a worker; no capture unless explicitly requested and authorized. */
    fun record(a:Activity,cancelled:()->Boolean):ByteArray {
        if(a.checkSelfPermission(Manifest.permission.RECORD_AUDIO)!=PackageManager.PERMISSION_GRANTED)return ByteArray(0)
        val size=AudioRecord.getMinBufferSize(RATE,AudioFormat.CHANNEL_IN_MONO,AudioFormat.ENCODING_PCM_16BIT)
        if(size<=0)return ByteArray(0)
        val rec=AudioRecord(MediaRecorder.AudioSource.MIC,RATE,AudioFormat.CHANNEL_IN_MONO,AudioFormat.ENCODING_PCM_16BIT,max(size,4096))
        val raw=ShortArray(RATE*5)
        try{
            if(rec.state!=AudioRecord.STATE_INITIALIZED)return ByteArray(0)
            rec.startRecording();var at=0
            while(at<raw.size&&!cancelled()){
                val n=rec.read(raw,at,min(1024,raw.size-at),AudioRecord.READ_BLOCKING)
                if(n<=0)break;at+=n
            }
            return if(!cancelled()&&at>=RATE/2)extract(raw.copyOf(at)) else ByteArray(0)
        }finally{runCatching{rec.stop()};rec.release();raw.fill(0)}
    }
}
