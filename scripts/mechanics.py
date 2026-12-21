"""Pack the 161 authentic mechanical/release samples from pinned Noct V6.3.
Separate from the note bank so existing CI cache and piano tuning are retained.
"""
import argparse, concurrent.futures, json, pathlib, re, struct, subprocess, tempfile
from bank import get_member, digest, ROOT, RATE
P=pathlib.Path
MANIFEST=json.loads((ROOT/'scripts/noct-mechanics-manifest.json').read_text())
def identify(name):
    if (m:=re.fullmatch(r'rel(\d+)\.flac',name)):return 0,20+int(m[1])
    if (m:=re.fullmatch(r'pedal([DU])([12])\.flac',name)):return (4 if m[1]=='D' else 5),int(m[2])-1
    m=re.fullmatch(r'harm(V3|S|L)([A-G])(#?)(\d+)\.flac',name)
    assert m, name
    root=12*(int(m[4])+1)+{'C':0,'D':2,'E':4,'F':5,'G':7,'A':9,'B':11}[m[2]]+(m[3]=='#')
    return {'V3':1,'S':2,'L':3}[m[1]],root
def build(root):
    out=ROOT/'app/src/main/assets/mechanics.bin'
    with out.open('wb') as f:
        f.write(struct.pack('<4sIII',b'OMEC',1,len(MANIFEST),RATE))
        for e in MANIFEST:
            p=root/e['path']
            assert digest(p.read_bytes())==e['sha256']
            typ,key=identify(p.name)
            # Original recorded decays, no noise loop or artificial impulses.
            pcm=subprocess.check_output(['ffmpeg','-v','error','-i',str(p),'-ac','2','-ar',str(RATE),'-f','s16le','pipe:1'])
            assert 8<=len(pcm)<=RATE*4*12 and len(pcm)%4==0,(p,len(pcm))
            f.write(struct.pack('<III',typ,key,len(pcm)//4));f.write(pcm)
    print('Packed',len(MANIFEST),'recorded noises and release tails:',out.stat().st_size,'bytes',digest(out.read_bytes()))
def main():
    arg=argparse.ArgumentParser();arg.add_argument('--extracted',type=P);args=arg.parse_args()
    if args.extracted:build(args.extracted);return
    with tempfile.TemporaryDirectory() as tmp:
        root=P(tmp)
        with concurrent.futures.ThreadPoolExecutor(max_workers=12) as ex:
            for i,future in enumerate(concurrent.futures.as_completed([ex.submit(get_member,root,e) for e in MANIFEST]),1):
                future.result()
                if i%20==0 or i==len(MANIFEST): print('Fetched mechanics',i,'/',len(MANIFEST),flush=True)
        build(root)
if __name__=='__main__':main()
