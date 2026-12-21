"""Convert exact CC0 FreePats compact SFZ to a predecoded mono PCM bank."""
import argparse, hashlib, json, pathlib, re, struct, subprocess, tempfile
P=pathlib.Path
ROOT=P(__file__).resolve().parents[1]
URL='https://freepats.zenvoid.org/Piano/UprightPianoKW/UprightPianoKW-small-SFZ+FLAC-20190703.7z'
ARCHIVE_HASH='e346ef198fcda0694fc66ddb80c2db2a1c700e96e3a1801930e3cebfed37047f'
PACKED_HASH='b64957617058f711acc7f5e464b8c25935f9625ff8363e89c76ef8a99012e85a'
MAP_HASH='b8f7ac4512fb1b9f3609ebfd9834a33c42778a8623335b7dde12131f79af8cf8'
def digest(data): return hashlib.sha256(data).hexdigest()
def from_archive(d):
    p=d/'kw.7z'
    subprocess.run(['curl','-fSL','--retry','3','--max-time','90',URL,'-o',str(p)],check=True)
    if digest(p.read_bytes())!=ARCHIVE_HASH: raise ValueError('bad archive hash')
    subprocess.run(['7z','x',str(p),'-o'+str(d)],check=True,stdout=subprocess.DEVNULL)
    f=next(d.rglob('*.sfz'))
    for part in f.read_text().split('<region>')[1:]:
        a=dict(re.findall(r'(\w+)=(\S+)',part)); name=f.parent/a['sample']
        yield [int(a[k]) for k in ('lokey','hikey','pitch_keycenter')], name.read_bytes()
def from_packed(p):
    raw=(p/'kw.bin').read_bytes(); meta=(p/'kw.json').read_bytes()
    if digest(raw)!=PACKED_HASH or digest(meta)!=MAP_HASH: raise ValueError('bad packed bank hash')
    for lo,hi,root,_,_,offset,size in json.loads(meta): yield [lo,hi,root],raw[offset:offset+size]
def main():
    p=argparse.ArgumentParser();p.add_argument('--packed',type=P);args=p.parse_args()
    out=ROOT/'app/src/main/assets/piano.bin';out.parent.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory() as tmp:
        zones=list(from_packed(args.packed) if args.packed else from_archive(P(tmp)))
        assert len(zones)==26 and sorted(n for (lo,hi,_),_ in zones for n in range(lo,hi+1))==list(range(21,109))
        with out.open('wb') as f:
            f.write(struct.pack('<4sII',b'OPNO',1,len(zones)))
            for (lo,hi,root),flac in zones:
                pcm=subprocess.run(['ffmpeg','-hide_banner','-loglevel','error','-i','pipe:0','-ac','1','-ar','44100','-f','s16le','pipe:1'],input=flac,check=True,stdout=subprocess.PIPE).stdout
                assert 0<len(pcm)<=44100*2*45 and len(pcm)%2==0
                f.write(struct.pack('<IIII',lo,hi,root,len(pcm)//2)); f.write(pcm)
    print('Prepared',out, out.stat().st_size,'bytes')
if __name__=='__main__': main()
