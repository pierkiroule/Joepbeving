package fr.pianorizon.organique

import android.media.AudioAttributes
import android.media.AudioFormat
import android.media.AudioTrack
import android.os.Handler
import android.os.Looper
import java.nio.ByteBuffer
import java.nio.ByteOrder
import kotlin.math.min
import kotlin.math.roundToInt

/** Parse the exact same immutable MVG1 clips used by the native engine. */
internal object GrainBank {
    const val RATE=16_000
    data class Grain(val family:Int,val samples:ShortArray){
        val durationMs:Int get()=(samples.size*1000f/RATE).roundToInt()
    }
    fun decode(bytes:ByteArray,personal:Boolean):List<Grain>{
        if(bytes.isEmpty())return emptyList()
        return runCatching{
            require(bytes.size in 8..1_500_000)
            val b=ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN)
            require(b.int==0x3147564d)
            val n=b.int;require(n in 1..(if(personal)12 else 64))
            val grains=List(n){
                require(b.remaining()>=8)
                val family=b.int;require(if(personal)family==4 else family in 0..3)
                val size=b.int;require(size in 480..16_000&&size<=b.remaining()/2)
                Grain(family,ShortArray(size){b.short})
            }
            require(!b.hasRemaining());grains
        }.getOrDefault(emptyList())
    }
}
/** Studio-only dry preview (main piano uses its own Oboe audio callback).
 *  No microphone, files, sample resynthesis or persistent player.
 */
internal class GrainAudition {
    private val ui=Handler(Looper.getMainLooper())
    private var track:AudioTrack?=null
    fun play(grain:GrainBank.Grain):Boolean {
        stop()
        return runCatching{
            val samples=ShortArray(grain.samples.size+GrainBank.RATE/12)
            for(i in grain.samples.indices){
                val edge=min(1f,min(i/96f,(grain.samples.size-1-i)/128f))
                samples[i]=(grain.samples[i]*edge*.72f).roundToInt().toShort()
            }
            val t=AudioTrack.Builder()
                .setAudioAttributes(AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_MEDIA).setContentType(AudioAttributes.CONTENT_TYPE_MUSIC).build())
                .setAudioFormat(AudioFormat.Builder().setEncoding(AudioFormat.ENCODING_PCM_16BIT).setSampleRate(GrainBank.RATE).setChannelMask(AudioFormat.CHANNEL_OUT_MONO).build())
                .setTransferMode(AudioTrack.MODE_STATIC).setBufferSizeInBytes(samples.size*2).build()
            track=t
            if(t.state!=AudioTrack.STATE_INITIALIZED||t.write(samples,0,samples.size)!=samples.size){stop();false}
            else {
                t.play()
                ui.postDelayed({if(track===t)stop()},grain.durationMs+240L)
                true
            }
        }.getOrElse{stop();false}
    }
    fun stop(){
        ui.removeCallbacksAndMessages(null)
        track?.let{runCatching{it.stop()};runCatching{it.release()}};track=null
    }
}
