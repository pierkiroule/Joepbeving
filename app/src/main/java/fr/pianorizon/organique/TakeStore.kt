package fr.pianorizon.organique

import android.content.Context
import android.util.AtomicFile
import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale
import java.util.UUID

data class TakeTag(val us: Long, val code: Int)
data class Take(
    val id:String, var title:String, val created:Long, val duration:Long,
    val events:LongArray, val tags:MutableList<TakeTag> = mutableListOf(),
    var revision:Int=0, var masteredRevision:Int=-1, var metrics:DoubleArray?=null, var sound:Int=SoundSettings.DEFAULT, var tuningHz:Int=440, var tone:Int=SoundSettings.DEFAULT_TONE, var ambience:Int=SoundSettings.DEFAULT_AMBIENCE, var milieu:Int=0, var personal:ByteArray=ByteArray(0)
)
object TakeStore {
    const val maxDuration=900_000_000L
    val labels=listOf("Plus doux","Plus profond","Plus chaleureux","Plus d’espace","Plus intime","Plus présent","Moins métallique","Moins saturé","Moins de réverbération","Plus de clarté")
    fun root(c:Context)=File(c.filesDir,"studio").apply{mkdirs()}
    fun dir(c:Context,t:Take)=File(root(c),t.id).apply{mkdirs()}
    fun path(c:Context,t:Take,name:String)=File(dir(c,t),name)
    fun validId(id:String)=id.matches(Regex("[a-f0-9-]{36}"))
    fun fresh(events:LongArray,duration:Long):Take{
        val now=System.currentTimeMillis()
        return Take(UUID.randomUUID().toString(),"Impro · "+SimpleDateFormat("dd/MM HH:mm",Locale.FRANCE).format(Date(now)),now,duration,events)
    }
    fun serialize(t:Take):String{
        val a=JSONArray();for(v in t.events)a.put(v)
        val tags=JSONArray();for(v in t.tags)tags.put(JSONArray().put(v.us).put(v.code))
        val r=JSONObject().put("format","O-Piano-1").put("id",t.id).put("title",t.title).put("created",t.created).put("duration",t.duration).put("events",a).put("tags",tags).put("sound",t.sound).put("tuningHz",t.tuningHz).put("tone",t.tone).put("ambience",t.ambience).put("milieu",t.milieu).put("revision",t.revision).put("masteredRevision",t.masteredRevision)
        if(t.personal.isNotEmpty())r.put("personalGrains",android.util.Base64.encodeToString(t.personal,android.util.Base64.NO_WRAP))
        t.metrics?.let { val m=JSONArray();for(x in it)m.put(x);r.put("metrics",m) }
        return r.toString()
    }
    fun parse(text:String,isImport:Boolean=false):Take{
        val j=JSONObject(text);require(j.getString("format")=="O-Piano-1")
        val id=j.getString("id");require(validId(id))
        val duration=j.getLong("duration");require(duration in 100_000L..maxDuration)
        val a=j.getJSONArray("events");require(a.length() in 4..600_000&&a.length()%4==0)
        val events=LongArray(a.length()){a.getLong(it)}
        var prior=-1L;var note=false
        for(i in events.indices step 4){
            require(events[i] in 0..duration&&events[i]>=prior&&events[i+1] in 128L..191L&&events[i+2] in 0L..127L&&events[i+3] in 0L..127L)
            prior=events[i];if((events[i+1].toInt() and 240)==144&&events[i+3]>0)note=true
        }
        require(note)
        val tags=mutableListOf<TakeTag>();val ta=j.optJSONArray("tags")?:JSONArray();require(ta.length()<=128)
        for(i in 0 until ta.length()){val x=ta.getJSONArray(i);val u=x.getLong(0);val code=x.getInt(1);require(u in -1..duration&&code in labels.indices);tags.add(TakeTag(u,code))}
        val title=j.optString("title","Impro").take(100).ifBlank{"Impro"}
        val result=Take(if(isImport)UUID.randomUUID().toString() else id,title,j.optLong("created",System.currentTimeMillis()),duration,events,tags,j.optInt("revision",0).coerceAtLeast(0))
        result.sound=SoundSettings.sanitize(j.optInt("sound",SoundSettings.DEFAULT))
        result.tuningHz=j.optInt("tuningHz",440).coerceIn(415,455)
        result.tone=SoundSettings.sanitizeTone(j.optInt("tone",SoundSettings.DEFAULT_TONE))
        result.ambience=SoundSettings.sanitizeAmbience(j.optInt("ambience",SoundSettings.DEFAULT_AMBIENCE))
        result.milieu=MilieuSettings.sanitize(j.optInt("milieu",0))
        val personal=j.optString("personalGrains","");require(personal.length<=MilieuSettings.MAX_BYTES*2)
        result.personal=if(personal.isBlank())ByteArray(0) else android.util.Base64.decode(personal,android.util.Base64.DEFAULT)
        require(MilieuSettings.valid(result.personal))
        if(!isImport){result.masteredRevision=j.optInt("masteredRevision",-1);val m=j.optJSONArray("metrics");if(m!=null&&m.length()==5)result.metrics=DoubleArray(5){m.getDouble(it)}}
        return result
    }
    @Synchronized fun save(c:Context,t:Take){
        val a=AtomicFile(path(c,t,"take.json"));val f=a.startWrite()
        try{f.write(serialize(t).toByteArray(Charsets.UTF_8));a.finishWrite(f)}catch(e:Exception){a.failWrite(f);throw e}
    }
    fun load(c:Context,id:String):Take?=if(!validId(id))null else runCatching{parse(AtomicFile(File(root(c),"$id/take.json")).readFully().toString(Charsets.UTF_8))}.getOrNull()
    fun list(c:Context)=root(c).listFiles()?.filter{it.isDirectory&&validId(it.name)}?.mapNotNull{load(c,it.name)}?.sortedByDescending{it.created}?:emptyList()
    fun titleFile(t:Take)=t.title.replace(Regex("[^\\p{L}\\p{N} _.-]"),"_").take(70).ifBlank{"O-Piano"}
    fun master(c:Context,t:Take)=path(c,t,"master-${t.masteredRevision}.wav")
    fun preview(c:Context,t:Take)=path(c,t,"master-${t.masteredRevision}-preview.wav")
    fun peaks(c:Context,t:Take)=path(c,t,"master-${t.masteredRevision}.peaks")
    fun hasMaster(c:Context,t:Take)=t.masteredRevision>=0&&master(c,t).isFile&&preview(c,t).isFile
    fun masterReady(c:Context,t:Take)=t.masteredRevision==t.revision&&hasMaster(c,t)
}

/** Captures exact note, pedal, and controller messages before they enter the DSP. */
class TakeRecorder {
    private val controls=Array(16){IntArray(2)}
    private var start=0L
    private var running=false
    private var capped=false
    private val data=ArrayList<Long>()
    @Synchronized fun isRunning()=running
    @Synchronized fun isCapped()=capped
    @Synchronized fun elapsed()=if(running)((System.nanoTime()-start)/1000).coerceAtMost(TakeStore.maxDuration) else 0L
    @Synchronized fun start(){
        data.clear();start=System.nanoTime();running=true;capped=false
        for(ch in 0..15)for(i in 0..1)if(controls[ch][i]!=0)add(0,0xb0 or ch,if(i==0)64 else 67,controls[ch][i])
    }
    private fun add(us:Long,s:Int,a:Int,b:Int){data.add(us);data.add(s.toLong());data.add(a.toLong());data.add(b.toLong())}
    @Synchronized fun observe(s:Int,a:Int,b:Int){
        if((s and 240)==176){if(a==64)controls[s and 15][0]=b;if(a==67)controls[s and 15][1]=b;if(a==121)controls[s and 15].fill(0)}
        if(!running||capped)return
        val us=(System.nanoTime()-start)/1000
        if(us>TakeStore.maxDuration||data.size>=599_800){capped=true;return}
        if((s and 240)==176&&a !in listOf(64,67,120,121,123))return
        add(us,s,a,b)
    }
    @Synchronized fun resetControls(){for(row in controls)row.fill(0)}
    @Synchronized fun stop():Take?{
        if(!running)return null
        val duration=elapsed();running=false
        val first=(data.indices step 4).firstOrNull{(data[it+1].toInt() and 240)==144&&data[it+3]>0}?:return null
        val leading=(data[first]-120_000L).coerceAtLeast(0)
        val values=LongArray(data.size){i->if(i%4==0)(data[i]-leading).coerceAtLeast(0) else data[i]}
        data.clear()
        val end=(duration-leading).coerceAtLeast(values[values.size-4]).coerceAtLeast(100_000L)
        return TakeStore.fresh(values,end)
    }
}
