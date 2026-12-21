package fr.pianorizon.organique

/** Running status, split buffers, MIDI real-time and SysEx filtering. */
class MidiParser(private val send: (Int, Int, Int) -> Unit) {
    private var status = 0
    private var first = -1
    private var sysex = false
    @Synchronized fun feed(data: ByteArray, offset: Int, count: Int) {
        for (i in offset until offset + count) {
            val b = data[i].toInt() and 255
            if (b >= 0xf8) continue
            if (b == 0xf0) { sysex = true; status = 0; first = -1; continue }
            if (b == 0xf7) { sysex = false; status = 0; first = -1; continue }
            if (sysex) continue
            if (b >= 0x80) { status = if (b < 0xf0) b else 0; first = -1; continue }
            if (status == 0) continue
            val op = status and 0xf0
            if (op == 0xc0 || op == 0xd0) continue
            if (first < 0) first = b else {
                if (op == 0x80 || op == 0x90 || op == 0xb0) send(status, first, b)
                first = -1
            }
        }
    }
}
