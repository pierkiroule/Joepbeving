package fr.pianorizon.organique

import android.content.res.AssetManager

object Native {
    init { System.loadLibrary("organique") }
    external fun load(assets: AssetManager): Boolean
    external fun start(device: Int): Boolean
    external fun stop()
    external fun setSound(code: Int)
    external fun setTuning(hz: Int)
    external fun setTone(code: Int)
    external fun setAmbience(code: Int)
    external fun setMilieu(code: Int)
    external fun auditionGrain(category: Int, index: Int): Boolean
    external fun stopGrainAudition()
    external fun loadPersonal(data: ByteArray): Boolean
    external fun event(status: Int, a: Int, b: Int)
    external fun panic()
    external fun startDemo(): Boolean
    external fun stopDemo()
    external fun stats(): IntArray
    external fun produce(events: LongArray, durationUs: Long, tags: LongArray, sound: Int, tuningHz: Int, tone: Int, ambience: Int, milieu: Int, personal: ByteArray, base: String): DoubleArray?
}
