package fr.pianorizon.organique

import android.app.Activity
import android.app.AlertDialog
import android.Manifest
import android.content.pm.PackageManager
import android.content.Context
import android.content.Intent
import android.graphics.Color
import android.graphics.Typeface
import android.graphics.drawable.GradientDrawable
import android.media.AudioDeviceCallback
import android.media.AudioDeviceInfo
import android.media.AudioManager
import android.media.midi.MidiDevice
import android.media.midi.MidiDeviceInfo
import android.media.midi.MidiInputPort
import android.media.midi.MidiManager
import android.media.midi.MidiOutputPort
import android.media.midi.MidiReceiver
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.view.Gravity
import android.view.WindowManager
import android.widget.Button
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.TextView
import java.util.Locale
import java.util.concurrent.atomic.AtomicLong

class MainActivity : Activity() {
    private val ui = Handler(Looper.getMainLooper())
    private lateinit var audio: AudioManager
    private var midi: MidiManager? = null
    private lateinit var status: TextView
    private lateinit var route: TextView
    private lateinit var metrics: TextView
    private lateinit var connect: Button
    private lateinit var activate: Button
    private lateinit var restore: Button
    private lateinit var listen: Button
    private lateinit var record: Button
    private lateinit var studio: Button
    private lateinit var palette: Button
    private lateinit var tune: Button
    private lateinit var milieuButton: Button
    private var milieu=MilieuSettings.DEFAULT
    private var personal=ByteArray(0)
    private var takeMilieu=0
    private var takePersonal=ByteArray(0)
    @Volatile private var captureCancelled=false
    private var capturing=false
    @Volatile private var captureSerial=0
    private var captureDialog:AlertDialog?=null
    private var milieuDialog:AlertDialog?=null
    private var tuningHz=432
    private var takeTuningHz=432
    private var sound=SoundSettings.DEFAULT
    private var tone=SoundSettings.DEFAULT_TONE
    private var ambience=SoundSettings.DEFAULT_AMBIENCE
    private var takeTone=SoundSettings.DEFAULT_TONE
    private var takeSound=SoundSettings.DEFAULT
    private var takeAmbience=SoundSettings.DEFAULT_AMBIENCE
    private val recorder=TakeRecorder()
    private var device: MidiDevice? = null
    private var source: MidiOutputPort? = null
    private var sink: MidiInputPort? = null
    private var generation = 0
    @Volatile private var receiving = false
    private var started = false
    private var loaded = false
    private var busy = false
    private var localMuted = false
    private var preferredRoute = 0
    private var name = ""
    private var noteCount = AtomicLong(0)
    private var previewPlaying = false
    private val ink = Color.parseColor("#EFE3D3")
    private val muted = Color.parseColor("#B3A091")
    private val gold = Color.parseColor("#E3B37C")
    private val bg = Color.parseColor("#171412")
    private fun dp(v: Int) = (v * resources.displayMetrics.density + .5f).toInt()
    private val refresh = object : Runnable {
        override fun run() {
            updateMetrics()
            ui.postDelayed(this, 600)
        }
    }
    private val audioCallback = object : AudioDeviceCallback() {
        override fun onAudioDevicesAdded(added: Array<out AudioDeviceInfo>) { maybeRouteChanged() }
        override fun onAudioDevicesRemoved(removed: Array<out AudioDeviceInfo>) { maybeRouteChanged() }
    }
    private val midiCallback = object : MidiManager.DeviceCallback() {
        override fun onDeviceAdded(info: MidiDeviceInfo) {
            if (started && device == null && !busy && !capturing && info.type == MidiDeviceInfo.TYPE_USB) connectMidi()
        }
        override fun onDeviceRemoved(info: MidiDeviceInfo) {
            if (device?.info?.id == info.id) {
                disconnectMidi(true)
                status.text = "Piano débranché. Si le clavier reste muet, réactive Local Control sur le piano."
                updateButtons()
            }
        }
    }
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        audio = getSystemService(Context.AUDIO_SERVICE) as AudioManager
        midi = getSystemService(Context.MIDI_SERVICE) as? MidiManager
        volumeControlStream = AudioManager.STREAM_MUSIC
        sound=SoundSettings.read(this)
        tone=SoundSettings.readTone(this)
        ambience=SoundSettings.readAmbience(this)
        tuningHz=TuningSettings.read(this)
        milieu=MilieuSettings.read(this);personal=MilieuSettings.load(this)
        if(personal.isEmpty())milieu=milieu and MilieuSettings.PERSONAL.inv()
        createUi()
        Thread {
            val ok = runCatching { Native.load(assets) }.getOrDefault(false)
            ui.post {
                if (isFinishing || isDestroyed) return@post
                loaded = ok; busy = false
                if(ok){Native.setSound(sound);Native.setTuning(tuningHz);Native.setTone(tone);Native.setAmbience(ambience);Native.setMilieu(milieu);if(!Native.loadPersonal(personal)){personal=ByteArray(0);milieu=milieu and MilieuSettings.PERSONAL.inv();Native.setMilieu(milieu)}}
                status.text = if (ok) "Écoute O•° ou branche ton piano en USB." else "La banque piano est introuvable ou invalide."
                updateButtons()
                if (started && ok && usbMidi() != null) connectMidi()
            }
        }.start()
    }
    override fun onStart() {
        super.onStart(); started = true
        audio.registerAudioDeviceCallback(audioCallback, ui)
        midi?.registerDeviceCallback(midiCallback, ui)
        ui.removeCallbacks(refresh); ui.post(refresh)
        if (loaded && usbMidi() != null && device == null) connectMidi()
    }
    override fun onStop() {
        milieuDialog?.dismiss();milieuDialog=null
        captureCancelled=true;captureSerial++;capturing=false;captureDialog?.dismiss();captureDialog=null
        finishRecording(false);started = false; cancelPreview(); ui.removeCallbacks(refresh)
        audio.unregisterAudioDeviceCallback(audioCallback); midi?.unregisterDeviceCallback(midiCallback)
        disconnectMidi(true); if (loaded) Native.stop(); preferredRoute = 0
        super.onStop()
    }
    private fun label(text: String, size: Float, color: Int = ink): TextView = TextView(this).apply {
        this.text = text; textSize = size; setTextColor(color); gravity = Gravity.CENTER; includeFontPadding = true
    }
    private fun button(text: String, primary: Boolean = false, action: () -> Unit): Button = Button(this).apply {
        this.text = text; isAllCaps = false; textSize = 16f; setTextColor(if (primary) bg else ink)
        background = GradientDrawable().apply { setColor(if (primary) gold else Color.parseColor("#2B2622")); cornerRadius = dp(18).toFloat() }
        setPadding(dp(20),dp(12),dp(20),dp(12)); minimumHeight = dp(54); setOnClickListener { action() }
    }
    private fun createUi() {
        val scroll = ScrollView(this).apply { setBackgroundColor(bg); fitsSystemWindows = true; isFillViewport = true }
        val col = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; gravity = Gravity.CENTER_HORIZONTAL; setPadding(dp(26),dp(40),dp(26),dp(28)) }
        fun add(view: android.view.View, bottom: Int) { col.addView(view, LinearLayout.LayoutParams(-1,-2).apply { bottomMargin = dp(bottom) }) }
        add(label("O•°", 70f, gold).apply { typeface = Typeface.create("serif",Typeface.NORMAL) }, 2)
        add(label("Le piano sensible", 23f), 6)
        add(label("Réveillez l’âme sensible de votre piano transnumérique.", 13f, muted), 32)
        status = label("Préparation des échantillons stéréo…",18f); add(status, 18)
        record = button("Enregistrer",true) { if(recorder.isRunning())finishRecording(true) else startRecording() }; add(record,10)
        studio = button("Mon Studio") { openStudio(null) }; add(studio,10)
        listen = button("Écouter la démo") { preview() }; add(listen,10)
        palette=button("Matière & mouvement") {
            SoundSettings.open(this,sound,tone,ambience) { value,newTone,newAmbience ->
                sound=value;tone=newTone;ambience=newAmbience
                SoundSettings.save(this,value);SoundSettings.saveTone(this,tone);SoundSettings.saveAmbience(this,newAmbience)
                Native.setSound(value);Native.setTone(tone);Native.setAmbience(newAmbience)
            }
        };add(palette,10)
        milieuButton=button("Milieu vivant •°") { openMilieu() };add(milieuButton,10)
        tune=button("Diapason · La $tuningHz Hz"){
            TuningSettings.open(this,tuningHz){hz->
                tuningHz=hz;TuningSettings.save(this,hz);Native.setTuning(hz);tune.text="Diapason · La $hz Hz"
            }
        };add(tune,10)
        connect = button("Connecter le piano") { connectMidi() }; add(connect, 10)
        activate = button("Activer O•°") { activateLocal() }; add(activate,10)
        restore = button("Restaurer le piano") { cancelPreview(); restoreLocal(); Native.panic(); if (localMuted) status.text = "Restauration impossible. Réactive Local Control sur le clavier." else status.text = "Piano original restauré."; updateButtons() }; add(restore,28)
        route = label("Sortie audio : —",14f, muted); add(route,12)
        metrics = label("Diagnostic en attente",13f,muted).apply { gravity = Gravity.START; typeface = Typeface.MONOSPACE; setPadding(dp(16),dp(16),dp(16),dp(16)); background = GradientDrawable().apply { setColor(Color.parseColor("#211D1A")); cornerRadius = dp(15).toFloat() } }; add(metrics,16)
        add(label("Le délai affiché n'est pas la latence acoustique totale. Sur le CLP-825, après un débranchement inattendu : DEMO/SONG + PIANO/VOICE, puis B3 pour réactiver Local Control si nécessaire.",12f,muted),0)
        scroll.addView(col);setContentView(scroll);busy=true;updateButtons()
    }
    private fun openMilieu(){
        if(!loaded||busy||capturing||recorder.isRunning())return
        milieuDialog=MilieuSettings.open(this,milieu,personal,{value->
            milieu=value;MilieuSettings.save(this,value);Native.setMilieu(value);updateButtons()
        },{requestCapture()},{replacePersonal(ByteArray(0));openMilieu()},
            audition={family,index->
                if(!started||busy||capturing)false
                else {
                    if(previewPlaying){cancelPreview();status.text=idleStatus();updateButtons()}
                    (Native.stats()[0]==1||startOutput())&&Native.auditionGrain(family,index)
                }
            },stopAudition={Native.stopGrainAudition()})
    }
    private fun requestCapture(){
        if(checkSelfPermission(Manifest.permission.RECORD_AUDIO)==PackageManager.PERMISSION_GRANTED)beginCapture()
        else requestPermissions(arrayOf(Manifest.permission.RECORD_AUDIO),91)
    }
    override fun onRequestPermissionsResult(requestCode:Int,permissions:Array<out String>,grantResults:IntArray){
        super.onRequestPermissionsResult(requestCode,permissions,grantResults)
        if(requestCode==91&&started){
            if(grantResults.firstOrNull()==PackageManager.PERMISSION_GRANTED)beginCapture()
            else {status.text="Micro non autorisé. Les matières intégrées restent disponibles.";openMilieu()}
        }
    }
    private fun replacePersonal(next:ByteArray){
        val wasRunning=Native.stats()[0]==1
        cancelPreview();Native.stop()
        try{
            if(!Native.loadPersonal(next)){status.text="Grains invalides.";return}
            try{MilieuSettings.savePersonal(this,next)}catch(e:Exception){Native.loadPersonal(personal);throw e}
            personal=next
            milieu=if(next.isEmpty())milieu and MilieuSettings.PERSONAL.inv() else milieu or MilieuSettings.PERSONAL
            MilieuSettings.save(this,milieu);Native.setMilieu(milieu)
            status.text=if(next.isEmpty())"Cueillette effacée." else "${MilieuSettings.count(next)} grains personnels disponibles."
        }catch(e:Exception){status.text="Cueillette non sauvegardée."}
        finally{if(wasRunning&&!startOutput()){restoreLocal();status.text="Sortie audio interrompue. Reconnecte le piano."};updateButtons()}
    }
    private fun beginCapture(){
        if(!loaded||busy||capturing||!started||recorder.isRunning())return
        val wasRunning=Native.stats()[0]==1
        val wasReceiving=receiving
        receiving=false;cancelPreview();Native.stop()
        capturing=true;captureCancelled=false;val token=++captureSerial;updateButtons()
        captureDialog=AlertDialog.Builder(this).setTitle("Cueillir le vivant")
            .setMessage("Fais frémir une feuille, frotte un tissu, souffle… 5 secondes. Le son brut ne sera pas conservé.")
            .setNegativeButton("Annuler"){_,_->captureCancelled=true}.setOnCancelListener{captureCancelled=true}.create()
        captureDialog?.show()
        Thread{
            val grains=runCatching{MilieuSettings.record(this){captureCancelled||token!=captureSerial}}.getOrDefault(ByteArray(0))
            ui.post{
                if(token!=captureSerial||!started||isDestroyed)return@post
                captureDialog?.dismiss();captureDialog=null;capturing=false
                if(!captureCancelled&&grains.isNotEmpty())replacePersonal(grains)
                else status.text=if(captureCancelled)"Cueillette annulée." else "Pas de matière sonore détectée. Approche le micro et réessaie."
                if(wasRunning){
                    if(startOutput())receiving=wasReceiving&&device!=null
                    else{restoreLocal();status.text="Sortie audio interrompue. Reconnecte le piano."}
                }
                updateButtons();openMilieu()
            }
        }.start()
    }
    @Suppress("DEPRECATION") private fun usbMidi(): MidiDeviceInfo? = midi?.devices?.filter { it.type == MidiDeviceInfo.TYPE_USB && it.outputPortCount>0 }?.sortedByDescending { isClavinova(deviceName(it)) }?.firstOrNull()
    private fun deviceName(info: MidiDeviceInfo): String {
        val p=info.properties
        return listOfNotNull(p.getString(MidiDeviceInfo.PROPERTY_NAME),p.getString(MidiDeviceInfo.PROPERTY_MANUFACTURER),p.getString(MidiDeviceInfo.PROPERTY_PRODUCT)).distinct().joinToString(" · ").ifBlank { "MIDI USB" }
    }
    private fun isClavinova(s: String) = s.uppercase(Locale.ROOT).replace(" ", "").contains("CLP-825") || s.uppercase(Locale.ROOT).contains("CLP825")
    private fun usbOutputs() = audio.getDevices(AudioManager.GET_DEVICES_OUTPUTS).filter { it.type == AudioDeviceInfo.TYPE_USB_DEVICE || it.type == AudioDeviceInfo.TYPE_USB_HEADSET || it.type == AudioDeviceInfo.TYPE_USB_ACCESSORY }
    private fun outputName(id: Int) = audio.getDevices(AudioManager.GET_DEVICES_OUTPUTS).firstOrNull { it.id==id }?.productName?.toString() ?: if(id>0) "Périphérique $id" else "Sortie système"
    private fun usbOutput() = usbOutputs().firstOrNull {
        val n=it.productName.toString()
        isClavinova(n)||n.contains("Clavinova",ignoreCase=true)
    } ?: usbOutputs().singleOrNull()
    private fun startOutput() : Boolean {
        val preferred = usbOutput()?.id ?: 0
        preferredRoute = preferred
        return Native.start(preferred)
    }
    private fun maybeRouteChanged() {
        if (!loaded || !started || busy || capturing) return
        val next = usbOutput()?.id ?: 0
        if (preferredRoute!=next && (device!=null || Native.stats()[0]==1)) {
            val wasPlaying=previewPlaying;cancelPreview();restoreLocal();Native.panic()
            if (!startOutput()) status.text="Sortie audio indisponible. Piano local restauré si possible."
            else if (wasPlaying && Native.startDemo()) { previewPlaying=true;status.text="Démo O•° · nouvelle sortie audio." }
            else if (device!=null) status.text="Sortie modifiée. Vérifie le routage, puis active O•°."
            else status.text="Sortie audio modifiée. Écoute O•°."
            updateButtons()
        }
    }
    private fun connectMidi() {
        if (!loaded || busy || !started || capturing) return
        if (device!=null) disconnectMidi(true)
        val info=usbMidi()
        if (info==null) { status.text="Aucun piano MIDI USB détecté. Vérifie le câble de données.";updateButtons();return }
        cancelPreview();if (!startOutput()) { status.text="Impossible d'ouvrir la sortie audio native.";updateButtons();return }
        name=deviceName(info);busy=true;status.text="Connexion à $name…";updateButtons()
        val token=++generation
        try {
            midi!!.openDevice(info,{ opened ->
                if (token!=generation || !started) { opened?.close();return@openDevice }
                busy=false
                if (opened==null) { status.text="Android n'a pas ouvert le périphérique MIDI.";updateButtons();return@openDevice }
                try {
                    val from=opened.openOutputPort(0) ?: error("Port MIDI entrant indisponible")
                    device=opened;source=from;sink=if(info.inputPortCount>0) opened.openInputPort(0) else null
                    val parser=MidiParser { s,a,b -> if(receiving){recorder.observe(s,a,b);Native.event(s,a,b);if((s and 0xf0)==0x90 && b>0)noteCount.incrementAndGet()} }
                    source!!.connect(object: MidiReceiver(){ override fun onSend(msg:ByteArray,offset:Int,count:Int,timestamp:Long){if(receiving)parser.feed(msg,offset,count)} })
                    noteCount.set(0);receiving=false;status.text="MIDI connecté. Vérification de la sortie audio…"
                    ui.postDelayed({if(token==generation && device!=null && started){if(isClavinova(name)&&confirmedUsbRoute()&&sink!=null)activateLocal() else {status.text="MIDI connecté. Vérifie la sortie puis active O•°.";updateButtons()}}},450)
                } catch(e: Exception) { opened.close();disconnectMidi(true);status.text="Connexion MIDI incomplète : ${e.message}" }
                updateButtons()
            },ui)
        } catch(e:Exception) { busy=false;status.text="Connexion refusée : ${e.message}";updateButtons() }
    }
    private fun confirmedUsbRoute():Boolean {
        val d=Native.stats();return d[0]==1 && usbOutputs().any { it.id==d[1] }
    }
    private fun activateLocal() {
        if(device==null || Native.stats()[0]!=1) return
        if (sink==null) {
            receiving=true;status.text="O•° actif. Désactive manuellement le son local si nécessaire."
        } else {
            try {
                // Only auto-mute a recognized CLP-825; explicit button is the
                // user's consent on other USB keyboards and audio routes.
                sink!!.send(byteArrayOf(0xb0.toByte(),122,0),0,3)
                localMuted=true;receiving=true;status.text="O•° actif · Joue une première note."
            } catch(e:Exception) { receiving=false;status.text="Local Control non envoyé. Réessaie ou désactive-le manuellement." }
        }
        updateButtons()
    }
    private fun restoreLocal() {
        finishRecording(false);receiving=false
        if (localMuted) {
            try { val p=sink ?: error("Port fermé");p.send(byteArrayOf(0xb0.toByte(),122,127),0,3);localMuted=false }
            catch(_:Exception){ /* Keep flag for the manual recovery message. */ }
        }
    }
    private fun disconnectMidi(restoreFirst:Boolean) {
        generation++;busy=false;receiving=false;cancelPreview()
        if(restoreFirst)restoreLocal()
        if(loaded)Native.panic()
        runCatching{source?.close()};runCatching{sink?.close()};runCatching{device?.close()}
        source=null;sink=null;device=null;name="";recorder.resetControls()
        updateButtons()
    }
    private fun idleStatus():String = when {
        receiving -> "O•° actif · Joue une première note."
        device!=null -> "MIDI connecté. Active O•° pour jouer."
        else -> "Écoute O•° ou branche ton piano en USB."
    }
    private fun cancelPreview() {
        if(previewPlaying) Native.stopDemo()
        previewPlaying=false
    }
    private fun preview() {
        if(!loaded||busy||!started)return
        if(previewPlaying){
            cancelPreview();status.text=idleStatus();updateButtons();return
        }
        // USB-audio independently of MIDI; without USB the native stream
        // uses Android's current media output (speaker or connected headset).
        if(Native.stats()[0]!=1&&!startOutput()){status.text="Audio natif indisponible.";updateButtons();return}
        if(!Native.startDemo()){status.text="Démo audio indisponible.";updateButtons();return}
        previewPlaying=true;status.text="Écoute de O•° · 29 secondes."
        updateButtons()
    }
    private fun openStudio(id:String?) {
        val intent=Intent(this,StudioActivity::class.java);if(id!=null)intent.putExtra("take",id);startActivity(intent)
    }
    private fun startRecording(){
        if(!receiving||!loaded||busy)return
        cancelPreview();takeSound=sound;takeTuningHz=tuningHz;takeTone=tone;takeAmbience=ambience;takeMilieu=milieu;takePersonal=if((milieu and MilieuSettings.PERSONAL)!=0)personal.copyOf() else ByteArray(0);recorder.start();status.text="Enregistrement MIDI · Joue librement.";updateButtons()
    }
    private fun finishRecording(open:Boolean){
        if(!recorder.isRunning())return
        val t=recorder.stop()
        if(t!=null){
            try{t.sound=takeSound;t.tuningHz=takeTuningHz;t.tone=takeTone;t.ambience=takeAmbience;t.milieu=takeMilieu;t.personal=takePersonal;TakeStore.save(this,t);status.text="Prise enregistrée.";if(open)openStudio(t.id)}
            catch(e:Exception){status.text="Impossible de sauvegarder la prise : ${e.message}"}
        }else status.text="Aucune note enregistrée."
        updateButtons()
    }
    private fun updateButtons() {
        if(!::connect.isInitialized)return
        connect.isEnabled=loaded&&!busy&&!recorder.isRunning()
        activate.isEnabled=loaded&&!busy&&device!=null&&!receiving
        restore.isEnabled=loaded&&(receiving||localMuted)
        listen.isEnabled=loaded&&!busy&&!recorder.isRunning()
        record.isEnabled=recorder.isRunning()||(loaded&&!busy&&receiving)
        studio.isEnabled=loaded&&!busy&&!recorder.isRunning()
        palette.isEnabled=loaded&&!busy&&!recorder.isRunning()
        tune.isEnabled=palette.isEnabled
        milieuButton.isEnabled=palette.isEnabled&&!capturing
        milieuButton.text=if((milieu and 31)!=0)"Milieu vivant •° · actif" else "Milieu vivant •°"
        record.text=if(recorder.isRunning())"Arrêter et produire" else "Enregistrer"
        listen.text=if(previewPlaying) "Arrêter la démo" else "Écouter la démo"
        for(b in listOf(connect,activate,restore,listen,record,studio,palette,tune,milieuButton)){if(capturing)b.isEnabled=false;b.alpha=if(b.isEnabled)1f else .38f}
    }
    private fun updateMetrics() {
        if(!loaded||capturing)return
        if(recorder.isRunning()){
            if(recorder.isCapped()||recorder.elapsed()>=TakeStore.maxDuration){finishRecording(false)}
            else { val sec=recorder.elapsed()/1_000_000;record.text=String.format(Locale.FRANCE,"Arrêter · %d:%02d",sec/60,sec%60) }
        }
        val d=Native.stats()
        if(previewPlaying&&(d[0]==0||d[12]==0)){
            previewPlaying=false;status.text=if(d[0]==0)"Démo interrompue. Réessaie." else idleStatus();updateButtons()
        }
        val usb=d[0]==1 && usbOutputs().any { it.id==d[1] }
        if(d[0]==0&&receiving){restoreLocal();status.text="Audio interrompu. Piano local restauré si possible. Reconnecte.";updateButtons()}
        route.text=if(d[0]==1) "Sortie : ${outputName(d[1])}${if(usb) " · USB" else ""}\n${d[2]} Hz · stéréo · ${if(d[11]==1) "faible latence" else "mode standard"}" else "Sortie audio : arrêtée"
        val buffer=if(d[2]>0)String.format(Locale.FRANCE,"%.1f ms",1000.0*d[3]/d[2])else "—"
        val injection=if(noteCount.get()>0)String.format(Locale.FRANCE,"%.2f ms",d[6]/1000.0)else "—"
        metrics.text="MIDI : ${if(device!=null) "connecté" else "—"}\nNotes reçues : ${noteCount.get()}\nInjection → moteur : $injection\nTampon : $buffer\nSous-alimentations : ${if(d[5]<0) "—" else d[5]}\nVoix actives : ${d[8]} / 64\nÉvénements perdus : ${d[9]}\nVoix refusées : ${d[10]}"
    }
}
