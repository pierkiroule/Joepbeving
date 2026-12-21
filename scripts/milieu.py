#!/usr/bin/env python3
"""Build a tiny CC0 grain bank from the pinned Terrarium audio folder.
No full-length sound is shipped. Run with the source directory as argument.
"""
import json, math, struct, subprocess, sys
from pathlib import Path
import numpy as np
RATE=16000
SOURCES=[
 (0,'grass.ogg',2,.16,'Fantozzi','https://opengameart.org/content/fantozzis-footsteps-grasssand-stone'),
 (0,'forest.ogg',4,.26,'TinyWorlds','https://opengameart.org/content/forest-ambience'),
 (1,'birds.ogg',5,.28,'isaiah658','https://opengameart.org/content/ambient-bird-sounds'),
 (1,'cicadas.ogg',3,.20,'Siobhan Leachman','https://commons.wikimedia.org/wiki/File:Chorus_Cicada_singing.ogg'),
 (2,'rain.ogg',5,.27,'Ylmir','https://opengameart.org/content/rain-loopable'),
 (2,'waves.ogg',3,.34,'RandomMind','https://opengameart.org/content/sea-and-river-wave-sounds'),
 (3,'fire.ogg',6,.22,'PagDev','https://opengameart.org/content/fireplace-sound-loop'),
]
def main():
    source=Path(sys.argv[1])
    root=Path(__file__).resolve().parents[1]
    result=[]; manifest=[]
    for category,name,count,duration,author,url in SOURCES:
        raw=subprocess.check_output(['ffmpeg','-v','error','-i',str(source/name),'-af','highpass=f=110,lowpass=f=6500','-ac','1','-ar',str(RATE),'-f','f32le','-'])
        data=np.frombuffer(raw,dtype='<f4').copy()
        size=int(duration*RATE)
        # Peaks of local energy relative to neighbouring samples discriminate
        # details from stationary noise. Spread picks to avoid duplicates.
        starts=list(range(0,len(data)-size+1,max(1,size//4)))
        def score(i):
            x=data[i:i+size]
            rms=float(np.sqrt(np.mean(x*x)))
            return rms*(.6+min(5.,float(np.max(np.abs(x)))/(rms+1e-8)))
        picks=[]
        for i in sorted(starts,key=score,reverse=True):
            if all(abs(i-j)>=size for j in picks):
                picks.append(i)
                if len(picks)==count:break
        for i in sorted(picks):
            x=data[i:i+size].copy(); x-=x.mean()
            rms=float(np.sqrt(np.mean(x*x))); peak=float(np.max(np.abs(x)))
            if rms<1e-5:continue
            x*=min(.18/rms,.85/max(peak,1e-6))
            fade=min(size//4,int(.018*RATE))
            ramp=np.linspace(0,1,fade,dtype=np.float32)**2
            x[:fade]*=ramp;x[-fade:]*=ramp[::-1]
            pcm=np.round(x*32767).astype('<i2').tobytes()
            result.append(struct.pack('<II',category,size)+pcm)
            manifest.append(dict(category=category,file=name,offset_sec=round(i/RATE,4),duration_sec=duration,author=author,license='CC0-1.0',source=url))
    (root/'app/src/main/assets/milieu.bin').write_bytes(b'MVG1'+struct.pack('<I',len(result))+b''.join(result))
    (root/'scripts/milieu-manifest.json').write_text(json.dumps({'mirror':'https://github.com/BrenoBertucci/Terrarium/tree/aadc04b5cba78c555f367887a6ecfddae8224f93/assets/audio','rate':RATE,'grains':manifest},indent=2)+'\n')
    print(len(result),'grains',sum(len(x) for x in result)+8,'bytes')
if __name__=='__main__':main()
