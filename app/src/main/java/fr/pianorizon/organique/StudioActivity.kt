package fr.pianorizon.organique

import android.app.Activity
import android.app.AlertDialog
import android.content.Intent
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.drawable.GradientDrawable
import android.media.AudioAttributes
import android.media.MediaPlayer
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.view.Gravity
import android.view.MotionEvent
import android.view.View
import android.view.WindowManager
import android.widget.*
import java.io.File
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.nio.file.Files
import java.nio.file.StandardCopyOption
import java.util.Locale
import java.util.UUID
import java.util.concurrent.atomic.AtomicBoolean

class StudioActivity:Activity() {
    companion object {private val worker=AtomicBoolean(false);private const val EXPORT=31;private const val BACKUP=32;private const val IMPORT=33}
    private val ui=Handler(Looper.getMainLooper())
    private val bg=Color.parseColor("#171412");private val ink=Color.parseColor("#EFE3D3");private val muted=Color.parseColor("#B3A091");private val gold=Color.parseColor("#E3B37C")
    private lateinit var col:LinearLayout
    private var take:Take?=null
    private var titleField:EditText?=null
    private var state:TextView?=null
    private var timeLabel:TextView?=null
    private var play:Button?=null
    private var produceButton:Button?=null
    private var exportButton:Button?=null
    private var backupButton:Button?=null
    private var tagList:LinearLayout?=null
    private var waveform:Waveform?=null
    private var seek:SeekBar?=null
    private var global:CheckBox?=null
    private var player:MediaPlayer?=null
    private var milieuDialog:AlertDialog?=null
    private var readyPlayer=false
    private var rendering=false
    private var position=0L
    private var seekDragging=false
    private var pendingExport:File?=null
    private var exporting=false
    private var tuningButton:Button?=null
    private fun dp(v:Int)=(v*resources.displayMetrics.density+.5f).toInt()
    private fun label(s:String,size:Float=15f,color:Int=ink)=TextView(this).apply{text=s;textSize=size;setTextColor(color);gravity=Gravity.CENTER;setPadding(dp(2),dp(3),dp(2),dp(3))}
    private fun button(s:String,primary:Boolean=false,onClick:()->Unit)=Button(this).apply{
        text=s;isAllCaps=false;textSize=15f;setTextColor(if(primary)bg else ink);minimumHeight=dp(48);setPadding(dp(12),dp(8),dp(12),dp(8))
        background=GradientDrawable().apply{setColor(if(primary)gold else Color.parseColor("#302A25"));cornerRadius=dp(14).toFloat()}
        setOnClickListener{onClick()}
    }
    private fun add(view:View,bottom:Int=8){col.addView(view,LinearLayout.LayoutParams(-1,-2).apply{bottomMargin=dp(bottom)})}
    private fun clock(us:Long):String {val sec=us.coerceAtLeast(0)/1_000_000;return "%d:%02d".format(sec/60,sec%60)}
    private fun totalUs(t:Take)=if(TakeStore.hasMaster(this,t)) ((t.metrics?.getOrNull(3)?:((t.duration+4_000_000)/1e6))*1e6).toLong() else t.duration
    private val tick=object:Runnable{
        override fun run(){
            val p=player
            if(p!=null&&readyPlayer&&!seekDragging){val current=runCatching{p.currentPosition*1000L}.getOrDefault(position);position=current;updateTimeline()}
            ui.postDelayed(this,100)
        }
    }
    override fun onCreate(savedInstanceState:Bundle?){
        super.onCreate(savedInstanceState);window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);volumeControlStream=android.media.AudioManager.STREAM_MUSIC
        showList()
        pendingExport=savedInstanceState?.getString("pendingExport")?.let{path->
            runCatching{File(path).canonicalFile.takeIf{it.isFile&&it.path.startsWith(TakeStore.root(this).canonicalPath+File.separator)}}.getOrNull()
        }
        val id=savedInstanceState?.getString("take")?:intent.getStringExtra("take")
        if(id!=null)TakeStore.load(this,id)?.let{open(it,autoRender=true)}
    }
    override fun onSaveInstanceState(out:Bundle){super.onSaveInstanceState(out);out.putString("take",take?.id);out.putString("pendingExport",pendingExport?.absolutePath)}
    override fun onStart(){super.onStart();ui.removeCallbacks(tick);ui.post(tick)}
    override fun onStop(){milieuDialog?.dismiss();milieuDialog=null;super.onStop();ui.removeCallbacks(tick);saveTitle();stopPlayer()}
    override fun onDestroy(){ui.removeCallbacksAndMessages(null);stopPlayer();super.onDestroy()}
    @Suppress("DEPRECATION")
    override fun onBackPressed(){if(rendering){Toast.makeText(this,"Production en cours. Patiente un instant.",Toast.LENGTH_SHORT).show();return};if(take!=null)showList() else super.onBackPressed()}
    private fun shell(){
        val scroll=ScrollView(this).apply{setBackgroundColor(bg);fitsSystemWindows=true;isFillViewport=true}
        col=LinearLayout(this).apply{orientation=LinearLayout.VERTICAL;setPadding(dp(22),dp(24),dp(22),dp(24))}
        scroll.addView(col);setContentView(scroll)
    }
    private fun saveTitle(){
        val t=take?:return;val title=titleField?.text?.toString()?.trim()?.take(100)?.ifBlank{"Impro"}?:return
        if(t.title!=title){t.title=title;runCatching{TakeStore.save(this,t)}.onFailure{Toast.makeText(this,"Titre non enregistré.",Toast.LENGTH_SHORT).show()}}
    }
    private fun showList(){
        if(rendering)return
        saveTitle();stopPlayer();take=null;titleField=null;shell()
        add(label("O•°  Studio",30f,gold),3);add(label("Mes œuvres",21f),18)
        val items=TakeStore.list(this)
        if(items.isEmpty())add(label("Enregistre une improvisation depuis le piano pour commencer.",16f,muted),18)
        for(t in items)add(button("${t.title}  ·  ${clock(t.duration)}\n"+if(TakeStore.masterReady(this,t))"Master HD prêt" else "À produire"){open(t,true)},10)
        add(button("Importer une sauvegarde MIDI + intentions"){importTake()},14)
        add(button("Retour au piano"){finish()})
    }
    private fun open(t:Take,autoRender:Boolean){
        if(rendering)return
        stopPlayer();take=t;position=0;seekDragging=false;shell()
        add(button("‹   Mes œuvres"){showList()},8)
        titleField=EditText(this).apply{setSingleLine(true);setText(t.title);textSize=23f;setTextColor(ink);setHintTextColor(muted);setSelectAllOnFocus(false);setOnFocusChangeListener{_,focused->if(!focused)saveTitle()}}
        add(titleField!!,8)
        state=label("",15f,muted);add(state!!,10)
        waveform=Waveform().apply{onSeek={f->seekTo((totalUs(t)*f).toLong())}}
        col.addView(waveform,LinearLayout.LayoutParams(-1,dp(100)).apply{bottomMargin=dp(1)})
        seek=SeekBar(this).apply{max=1000;progress=0;setOnSeekBarChangeListener(object:SeekBar.OnSeekBarChangeListener{
            override fun onProgressChanged(sb:SeekBar,v:Int,fromUser:Boolean){if(fromUser)seekTo(totalUs(t)*v/1000)}
            override fun onStartTrackingTouch(sb:SeekBar){seekDragging=true}
            override fun onStopTrackingTouch(sb:SeekBar){seekDragging=false}
        })}
        add(seek!!,0);timeLabel=label("0:00",13f,muted);add(timeLabel!!,10)
        play=button("Écouter le master",true){togglePlay()};add(play!!,10)
        add(label("Qu'aimerais-tu entendre ici ?",18f),4)
        global=CheckBox(this).apply{text="Sur toute l’œuvre";setTextColor(ink)};add(global!!,4)
        val grid=LinearLayout(this).apply{orientation=LinearLayout.VERTICAL}
        for(i in TakeStore.labels.indices step 2){
            val row=LinearLayout(this).apply{orientation=LinearLayout.HORIZONTAL}
            for(j in i..i+1){val b=button(TakeStore.labels[j]){addTag(j)}
                row.addView(b,LinearLayout.LayoutParams(0,-2,1f).apply{if(j==i)rightMargin=dp(6)})}
            grid.addView(row,LinearLayout.LayoutParams(-1,-2).apply{bottomMargin=dp(5)})
        }
        add(grid,6)
        tagList=LinearLayout(this).apply{orientation=LinearLayout.VERTICAL};add(tagList!!,6)
        add(button("Matière & mouvement"){
            if(!rendering){
                var draft=t.sound;var draftTone=t.tone;var draftAmbience=t.ambience
                SoundSettings.open(this,t.sound,t.tone,t.ambience,onClose={
                    if(draft!=t.sound||draftTone!=t.tone||draftAmbience!=t.ambience){t.sound=draft;t.tone=draftTone;t.ambience=draftAmbience;t.revision++
                        runCatching{TakeStore.save(this,t)}.onFailure{Toast.makeText(this,"Sauvegarde impossible.",Toast.LENGTH_SHORT).show()}
                        updateProject()
                    }
                }){v,newTone,newAmbience->draft=v;draftTone=newTone;draftAmbience=newAmbience}
            }
        },8)
        add(button("Milieu vivant •°"){
            if(!rendering)milieuDialog=MilieuSettings.open(this,t.milieu,t.personal,{code->
                if(t.milieu!=code){t.milieu=code;t.revision++
                    runCatching{TakeStore.save(this,t)}.onFailure{Toast.makeText(this,"Sauvegarde impossible.",Toast.LENGTH_SHORT).show()}
                    updateProject()
                }
            },beforeAudition={stopPlayer()})
        },8)
        tuningButton=button("Diapason · La ${t.tuningHz} Hz"){
            if(!rendering)TuningSettings.open(this,t.tuningHz){hz->
                if(hz!=t.tuningHz){
                    t.tuningHz=hz;t.revision++
                    runCatching{TakeStore.save(this,t)}.onFailure{Toast.makeText(this,"Sauvegarde impossible.",Toast.LENGTH_SHORT).show()}
                    updateProject()
                }
            }
        };add(tuningButton!!,8)
        produceButton=button("Produire mon œuvre",true){produce()};add(produceButton!!,8)
        exportButton=button("Exporter le master WAV"){chooseExport()};add(exportButton!!,6)
        backupButton=button("Sauvegarder le projet MIDI + tags"){export(true)};add(backupButton!!,8)
        updateProject();updateTags();updateTimeline()
        if(autoRender&&!TakeStore.hasMaster(this,t))produce()
    }
    private fun updateProject(){
        val t=take?:return
        val has=TakeStore.hasMaster(this,t);val fresh=TakeStore.masterReady(this,t)
        if(!rendering){
            state?.text=when{
                fresh->t.metrics?.let {String.format(Locale.FRANCE,"Master HD · %.1f LUFS · %.1f dBTP estimés%s",it[0],it[1],if(it[4]>0)" · ${it[4].toInt()} voix refusées" else "")}?:"Master HD prêt"
                has->"Intentions modifiées · le master précédent reste écoutable."
                else->"Prise MIDI enregistrée. Produis ton premier master."
            }
        }
        play?.isEnabled=has&&!rendering;produceButton?.isEnabled=!rendering;titleField?.isEnabled=!rendering
        produceButton?.text=if(rendering)"Production en cours…" else if(has)"Reproduire mon œuvre" else "Produire mon œuvre"
        exportButton?.isEnabled=fresh&&!rendering&&!exporting;backupButton?.isEnabled=!rendering&&!exporting
        tuningButton?.isEnabled=!rendering;tuningButton?.text="Diapason · La ${t.tuningHz} Hz"
        val peaks=if(has)runCatching{val bytes=TakeStore.peaks(this,t).readBytes();require(bytes.size==960);val b=ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN);FloatArray(240){b.float}}.getOrNull() else null
        waveform?.peaks=peaks?:FloatArray(240).also{a->for(i in t.events.indices step 4)if((t.events[i+1].toInt() and 240)==144&&t.events[i+3]>0){val bin=(t.events[i]*a.size/t.duration).toInt().coerceIn(0,a.lastIndex);a[bin]=maxOf(a[bin],t.events[i+3]/127f)}}
        waveform?.invalidate()
    }
    private fun updateTimeline(){
        val t=take?:return;val total=totalUs(t)
        val f=(position.toDouble()/total).coerceIn(0.0,1.0).toFloat()
        if(!seekDragging)seek?.progress=(f*1000).toInt()
        timeLabel?.text="${clock(position)}  /  ${clock(total)}"
        waveform?.fraction=f;waveform?.markers=t.tags.filter{it.us>=0}.map{(it.us.toDouble()/total).toFloat()};waveform?.invalidate()
    }
    private fun seekTo(us:Long){
        val t=take?:return;position=us.coerceIn(0,totalUs(t));if(readyPlayer)runCatching{player?.seekTo((position/1000).toInt())};updateTimeline()
    }
    private fun addTag(code:Int){
        if(rendering)return
        val t=take?:return;if(t.tags.size>=128){Toast.makeText(this,"Limite de 128 intentions.",Toast.LENGTH_SHORT).show();return}
        t.tags.add(TakeTag(if(global?.isChecked==true)-1 else position.coerceAtMost(t.duration),code));t.revision++
        runCatching{TakeStore.save(this,t)}.onFailure{Toast.makeText(this,"Sauvegarde impossible.",Toast.LENGTH_SHORT).show()}
        updateTags();updateProject();updateTimeline()
    }
    private fun updateTags(){
        val t=take?:return;val area=tagList?:return;area.removeAllViews()
        t.tags.forEachIndexed{i,tag->
            val row=LinearLayout(this).apply{orientation=LinearLayout.HORIZONTAL;gravity=Gravity.CENTER_VERTICAL}
            row.addView(label("${if(tag.us<0)"Toute l’œuvre" else clock(tag.us)} · ${TakeStore.labels[tag.code]}",13f,ink),LinearLayout.LayoutParams(0,-2,1f))
            row.addView(button("×"){if(!rendering){t.tags.removeAt(i);t.revision++;runCatching{TakeStore.save(this,t)};updateTags();updateProject();updateTimeline()}},LinearLayout.LayoutParams(dp(48),dp(42)))
            area.addView(row)
        }
    }
    private fun stopPlayer(){runCatching{player?.release()};player=null;readyPlayer=false;play?.text="Écouter le master"}
    private fun togglePlay(){
        val t=take?:return;if(rendering||!TakeStore.hasMaster(this,t))return
        if(readyPlayer){val p=player?:return;if(p.isPlaying){p.pause();play?.text="Reprendre"}else{p.start();play?.text="Pause"};return}
        stopPlayer()
        try{
            val p=MediaPlayer();player=p
            p.setAudioAttributes(AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_MEDIA).setContentType(AudioAttributes.CONTENT_TYPE_MUSIC).build())
            p.setDataSource(TakeStore.preview(this,t).absolutePath)
            p.setOnPreparedListener{if(player===p){readyPlayer=true;p.seekTo((position/1000).toInt().coerceAtMost((p.duration-1).coerceAtLeast(0)));p.start();play?.text="Pause"}}
            p.setOnCompletionListener{if(player===p){position=0;p.seekTo(0);play?.text="Réécouter";updateTimeline()}}
            p.setOnErrorListener{_,_,_->stopPlayer();state?.text="Lecture indisponible sur cette sortie.";true}
            play?.text="Ouverture…";p.prepareAsync()
        }catch(e:Exception){stopPlayer();state?.text="Lecture impossible : ${e.message}"}
    }
    private fun produce(){
        val t=take?:return;if(rendering||!worker.compareAndSet(false,true))return
        saveTitle();stopPlayer();rendering=true;state?.text="Mixage, acoustique et mesure du master…";updateProject()
        val revision=t.revision;val tags=LongArray(t.tags.size*2){i->if(i%2==0)t.tags[i/2].us else t.tags[i/2].code.toLong()}
        val ctx=applicationContext;val d=TakeStore.dir(ctx,t);val base=File(d,"render-"+UUID.randomUUID()).absolutePath
        Thread{
            var failure:String?=null
            try{
                require(Native.load(ctx.assets)){"Banque de piano indisponible."}
                val seconds=t.duration/1e6+4
                require(d.usableSpace>(seconds*48000*18).toLong()+24_000_000){"Espace de stockage insuffisant."}
                val metrics=Native.produce(t.events,t.duration,tags,t.sound,t.tuningHz,t.tone,t.ambience,t.milieu,t.personal,base)?:error("Le calcul du master a échoué.")
                for(suffix in listOf(".wav","-preview.wav",".peaks")){
                    val from=File(base+suffix);require(from.isFile&&from.length()>0)
                    Files.move(from.toPath(),File(d,"master-"+revision+suffix).toPath(),StandardCopyOption.REPLACE_EXISTING)
                }
                val prior=t.masteredRevision;t.masteredRevision=revision;t.metrics=metrics;TakeStore.save(ctx,t)
                if(prior>=0&&prior!=revision)for(suffix in listOf(".wav","-preview.wav",".peaks"))File(d,"master-"+prior+suffix).delete()
            }catch(e:Exception){failure=e.message?:"Erreur de production."}
            finally{for(suffix in listOf(".f32",".wav","-preview.wav",".peaks"))File(base+suffix).delete();worker.set(false)}
            runOnUiThread{
                if(isDestroyed||isFinishing)return@runOnUiThread
                rendering=false;position=position.coerceAtMost(totalUs(t));updateProject();updateTags();updateTimeline()
                if(failure!=null)state?.text=failure
                else {state?.append("\nNouvelle version prête à écouter.");}
            }
        }.start()
    }
    private fun chooseExport(){
        val t=take?:return;if(rendering||exporting||!TakeStore.masterReady(this,t))return
        AlertDialog.Builder(this).setTitle("Format d’export")
            .setItems(arrayOf("WAV 16 bits · écoute compatible","WAV 24 bits · production studio")){_,i->export(false,i==1)}
            .setNegativeButton("Annuler",null).show()
    }
    private fun export(backup:Boolean,hd:Boolean=false){
        val t=take?:return;if(rendering||exporting)return;saveTitle()
        if(!backup&&!TakeStore.masterReady(this,t))return
        pendingExport=if(backup)TakeStore.path(this,t,"take.json") else if(hd)TakeStore.master(this,t) else TakeStore.preview(this,t)
        val i=Intent(Intent.ACTION_CREATE_DOCUMENT).apply{addCategory(Intent.CATEGORY_OPENABLE);type=if(backup)"application/json" else "audio/wav";putExtra(Intent.EXTRA_TITLE,TakeStore.titleFile(t)+if(backup)".opiano.json" else if(hd)"-24bit.wav" else "-16bit.wav")}
        @Suppress("DEPRECATION")
        startActivityForResult(i,if(backup)BACKUP else EXPORT)
    }
    private fun importTake(){
        val i=Intent(Intent.ACTION_OPEN_DOCUMENT).apply{type="*/*";addCategory(Intent.CATEGORY_OPENABLE)}
        @Suppress("DEPRECATION")
        startActivityForResult(i,IMPORT)
    }
    @Deprecated("Activity API used for storage access")
    override fun onActivityResult(requestCode:Int,resultCode:Int,data:Intent?){
        super.onActivityResult(requestCode,resultCode,data);val uri=data?.data
        if(resultCode!=RESULT_OK||uri==null){pendingExport=null;return}
        try{
            if(requestCode==IMPORT){
                val bytes=contentResolver.openInputStream(uri)?.use{inp->
                    val out=java.io.ByteArrayOutputStream();val b=ByteArray(8192)
                    while(true){val n=inp.read(b);if(n<=0)break;require(out.size()+n<=12_000_000){"Fichier trop volumineux."};out.write(b,0,n)}
                    out.toByteArray()
                }?:error("Fichier inaccessible.")
                val imported=TakeStore.parse(bytes.toString(Charsets.UTF_8),true);TakeStore.save(this,imported);open(imported,true)
            }else if(requestCode==EXPORT||requestCode==BACKUP){
                val f=pendingExport?:error("Fichier indisponible.")
                // Export the exact auditioned 16-bit PCM file, or the 24-bit
                // master, with explicit truncation and read-back integrity check.
                val source=f.inputStream();val expected=f.length();val resolver=applicationContext.contentResolver
                exporting=true;updateProject()
                Thread {
                    val result=runCatching{
                        val digest=java.security.MessageDigest.getInstance("SHA-256")
                        source.use{inp->
                            val out=resolver.openOutputStream(uri,"wt")?:error("Destination inaccessible.")
                            out.use{dst->
                                val b=ByteArray(65536);var count=0L
                                while(true){val n=inp.read(b);if(n<0)break;if(n==0)continue;dst.write(b,0,n);digest.update(b,0,n);count+=n}
                                require(count==expected){"Copie incomplète."}
                            }
                        }
                        val hash=digest.digest()
                        // Some document providers are write-only. When readable,
                        // verify the bytes rather than trusting their reported size.
                        val readback=runCatching{resolver.openInputStream(uri)}.getOrNull()
                        if(readback!=null){
                            val check=java.security.MessageDigest.getInstance("SHA-256")
                            readback.use{inp->val b=ByteArray(65536);while(true){val n=inp.read(b);if(n<0)break;if(n>0)check.update(b,0,n)}}
                            require(hash.contentEquals(check.digest())){"Le fichier exporté diffère du master. Réessaie."}
                        }
                        readback!=null
                    }
                    runOnUiThread{
                        exporting=false
                        if(!isDestroyed){
                            updateProject()
                            Toast.makeText(this,result.fold({if(it)"Fichier exporté et vérifié." else "Fichier exporté (relecture indisponible)."},{"Export impossible : ${it.message}"}),Toast.LENGTH_LONG).show()
                        }
                    }
                }.start()
            }
        }catch(e:Exception){Toast.makeText(this,e.message?:"Export/import impossible.",Toast.LENGTH_LONG).show()}
        pendingExport=null
    }
    inner class Waveform:View(this@StudioActivity){
        var peaks=FloatArray(240);var fraction=0f;var markers=listOf<Float>();var onSeek:((Float)->Unit)?=null
        private val paint=Paint(Paint.ANTI_ALIAS_FLAG)
        override fun onDraw(c:Canvas){
            super.onDraw(c);c.drawColor(Color.parseColor("#24201D"));val mid=height/2f;val step=width.toFloat()/peaks.size
            for(i in peaks.indices){val x=(i+.5f)*step;val h=maxOf(1f,peaks[i].coerceIn(0f,1f)*height*.47f);paint.color=if(x<=width*fraction)gold else muted;paint.strokeWidth=maxOf(1f,step*.63f);c.drawLine(x,mid-h,x,mid+h,paint)}
            paint.color=Color.parseColor("#E4B47A");for(v in markers){val x=v*width;paint.strokeWidth=dp(1).toFloat();c.drawLine(x,0f,x,height.toFloat(),paint);c.drawCircle(x,dp(5).toFloat(),dp(3).toFloat(),paint)}
            paint.color=ink;paint.strokeWidth=dp(2).toFloat();c.drawLine(width*fraction,0f,width*fraction,height.toFloat(),paint)
        }
        override fun onTouchEvent(event:MotionEvent):Boolean{
            if(event.action==MotionEvent.ACTION_DOWN||event.action==MotionEvent.ACTION_MOVE){parent.requestDisallowInterceptTouchEvent(true);onSeek?.invoke((event.x/width.coerceAtLeast(1)).coerceIn(0f,1f));return true}
            if(event.action==MotionEvent.ACTION_UP){parent.requestDisallowInterceptTouchEvent(false);performClick();return true}
            return super.onTouchEvent(event)
        }
        override fun performClick():Boolean{super.performClick();return true}
    }
}
