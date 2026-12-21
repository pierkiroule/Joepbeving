"""Prepare the pinned CC0 FreePats stereo, two-velocity upright piano bank.
No network access or decoding is needed at runtime."""
import argparse, hashlib, pathlib, re, struct, subprocess, tempfile
P=pathlib.Path
ROOT=P(__file__).resolve().parents[1]
URL='https://freepats.zenvoid.org/Piano/UprightPianoKW/UprightPianoKW-SFZ+FLAC-20220221.7z'
ARCHIVE_HASH='3a66da3b25a2fd9499d90bcf09f1aee4431825796e249361b48af59b1201e703'
def digest(data): return hashlib.sha256(data).hexdigest()
def get_source(d, archive=None):
    p=archive or d/'kw.7z'
    if archive is None:
        subprocess.run(['curl','-fSL','--retry','3','--max-time','120',URL,'-o',str(p)],check=True)
    if digest(p.read_bytes())!=ARCHIVE_HASH: raise ValueError('bad archive hash')
    subprocess.run(['7z','x',str(p),'-o'+str(d)],check=True,stdout=subprocess.DEVNULL)
    return d

def zones(root):
    file=next(root.rglob('UprightPianoKW-20220221.sfz'))
    layer=None; groups=re.split(r'(<group>|<region>)',file.read_text())
    for tag,part in zip(groups[1::2],groups[2::2]):
        a=dict(re.findall(r'(\w+)=(\S+)',part))
        if tag=='<group>':
            layer=0 if a.get('hivel')=='80' else 1 if a.get('lovel')=='81' else None
        elif tag=='<region>':
            assert layer in (0,1)
            if 'key' in a: lo=hi=key=int(a['key'])
            else: lo,hi,key=(int(a[k]) for k in ('lokey','hikey','pitch_keycenter'))
            # Preserve natural recorded decays instead of looping. The source
            # stereo PCM is unmodified apart from 16-bit packing.
            yield (lo,hi,key,layer),file.parent/a['sample']

def main():
    p=argparse.ArgumentParser();p.add_argument('--archive',type=P);p.add_argument('--extracted',type=P,help='Local development: trusted extracted pinned archive');args=p.parse_args()
    out=ROOT/'app/src/main/assets/piano.bin';out.parent.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory() as tmp:
        root=args.extracted or get_source(P(tmp),args.archive)
        entries=list(zones(root))
        assert len(entries)==66
        for layer in (0,1): assert sorted(n for (lo,hi,_,v),_ in entries if v==layer for n in range(lo,hi+1))==list(range(21,109))
        with out.open('wb') as f:
            f.write(struct.pack('<4sII',b'OPNO',2,len(entries)))
            for (lo,hi,key,layer),path in entries:
                pcm=subprocess.run(['ffmpeg','-hide_banner','-loglevel','error','-i',str(path),'-ac','2','-ar','44100','-f','s16le','pipe:1'],check=True,stdout=subprocess.PIPE).stdout
                assert 8<=len(pcm)<=44100*4*45 and len(pcm)%4==0
                f.write(struct.pack('<IIIII',lo,hi,key,layer,len(pcm)//4));f.write(pcm)
    print('Prepared',len(entries),'true stereo regions:',out.stat().st_size,'bytes',digest(out.read_bytes()))
if __name__=='__main__': main()
