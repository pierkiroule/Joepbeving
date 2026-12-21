package fr.pianorizon.organique

import android.content.res.AssetManager

object Native {
    init { System.loadLibrary("organique") }
    external fun load(assets: AssetManager): Boolean
    external fun start(device: Int): Boolean
    external fun stop()
    external fun event(status: Int, a: Int, b: Int)
    external fun panic()
    external fun startDemo(): Boolean
    external fun stopDemo()
    external fun stats(): IntArray
}
