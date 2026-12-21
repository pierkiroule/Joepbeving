"""Build O•° from Noct-Salamander V6.3 (CC BY 3.0).
Fetch only 90 pinned stereo recordings, not the entire 810 MB ZIP.
Bank v3 contains three dynamic layers and the source's exact per-key tuning,
amplitude corrections and start offsets. Runtime needs no network or decoder.
"""
import argparse, concurrent.futures, hashlib, json, pathlib, re, struct, subprocess, tempfile, time, urllib.request, zlib
P=pathlib.Path
ROOT=P(__file__).resolve().parents[1]
MANIFEST=json.loads((ROOT/'scripts/noct-manifest.json').read_text())
ARCHIVE='httpswww.ir.isas.jaxa.jpcyamauchaccuratesalamander/NoctSalamanderGrandPianoV6.3_48khz24bit_flac.zip'
URLS=['https://dn721902.ca.archive.org/0/items/'+ARCHIVE,'https://archive.org/download/'+ARCHIVE]
ARCHIVE_SIZE=848897072
LAYERS=(3,7,10)
RATE=44100
def digest(b):return hashlib.sha256(b).hexdigest()
def get_member(root, e):
    p=root/e['path']
    if p.exists() and digest(p.read_bytes())==e['sha256']:return
    start=e['offset']
    end=min(ARCHIVE_SIZE-1,start+e['compressed']+30+len(e['path'].encode())+1024)
    for attempt in range(4):
        try:
            req=urllib.request.Request(URLS[attempt%len(URLS)],headers={'Range':f'bytes={start}-{end}','User-Agent':'O-piano-bank/3.0'})
            with urllib.request.urlopen(req,timeout=60) as r:
                if r.status!=206 or not r.headers.get('Content-Range','').startswith(f'bytes {start}-'):raise ValueError('server did not honor range')
                raw=r.read(end-start+2)
            h=struct.unpack_from('<4s5H3I2H',raw)
            if h[0]!=b'PK\x03\x04':raise ValueError('bad ZIP local header')
            at=30+h[-2]+h[-1]
            data=raw[at:at+e['compressed']]
            b=zlib.decompress(data,-15) if e['method']==8 else data
            if len(b)!=e['size'] or digest(b)!=e['sha256']:raise ValueError('checksum mismatch')
            p.parent.mkdir(parents=True,exist_ok=True);p.write_bytes(b);return
        except Exception as exc:
            print(f'Retrying {e["path"]}: {exc}',flush=True);time.sleep(attempt+1)
    raise RuntimeError(e['path'])
def build(root):
    for e in MANIFEST:
        p=root/e['path']
        if not p.exists() or digest(p.read_bytes())!=e['sha256']:raise ValueError('Missing or changed pinned member: '+e['path'])
    sfz=(root/'sfz_minimum/Noct-SalamanderGrandPiano_flat.sfz').read_text()
    keys={}
    regions={}
    group={}
    for line in sfz.splitlines():
        line=line.split('//',1)[0].strip()
        props=dict(re.findall(r'(\w+)=(\S+)',line))
        if line.startswith('<group>'):group=props
        if not line.startswith('<region>'):continue
        sample=props.get('sample','').replace('\\','/').removeprefix('../')
        m=re.fullmatch(r'48khz24bit/(\d{3})_[A-G]#?\d+v(\d{2})\.flac',sample)
        if not m or int(m[2]) not in LAYERS:continue
        note=int(props['lokey']);layer=LAYERS.index(int(m[2]));rootnote=int(props['pitch_keycenter'])
        assert 21<=note<=108 and int(props['hikey'])==note
        keys[(note,layer)]=(int(group.get('tune','0')),round(int(group.get('offset','0'))*RATE/48000),round(float(props.get('volume','0'))*100))
        regions.setdefault((rootnote,layer,sample),[]).append(note)
    assert len(regions)==90 and len(keys)==88*3
    assert all(v==list(range(min(v),max(v)+1)) for v in regions.values())
    out=ROOT/'app/src/main/assets/piano.bin';out.parent.mkdir(parents=True,exist_ok=True)
    with out.open('wb') as f:
        # Bank v4 states its own layer count and where the takes change, so the
        # engine no longer hard-codes one library's velocity layout.
        f.write(struct.pack('<4sIIII',b'OPNO',4,len(regions),RATE,3))
        f.write(struct.pack('<II',52,86))
        for note in range(21,109):
            for layer in range(3):
                cents,offset,db=keys[note,layer]
                f.write(struct.pack('<III',cents+100,offset,db+1000))
        for (rootnote,layer,sample),notes in sorted(regions.items()):
            # Preserve long bass decays; trim only very long recordings to
            # limit memory, with a slow fade rather than looping.
            limit=13 if rootnote<48 else 10 if rootnote<72 else 7
            path=root/sample
            duration=float(subprocess.check_output(['ffprobe','-v','error','-show_entries','format=duration','-of','default=noprint_wrappers=1:nokey=1',str(path)]))
            opts=['-af',f'afade=t=out:st={limit-.65}:d=0.65','-t',str(limit)] if duration>limit else []
            pcm=subprocess.check_output(['ffmpeg','-v','error','-i',str(path),*opts,'-ac','2','-ar',str(RATE),'-f','s16le','pipe:1'])
            assert 8<=len(pcm)<=RATE*4*14 and len(pcm)%4==0
            f.write(struct.pack('<IIIII',min(notes),max(notes),rootnote,layer,len(pcm)//4));f.write(pcm)
    print('Prepared',len(regions),'stereo samples:',out.stat().st_size,'bytes',digest(out.read_bytes()))
def main():
    arg=argparse.ArgumentParser();arg.add_argument('--extracted',type=P);args=arg.parse_args()
    if args.extracted:build(args.extracted);return
    with tempfile.TemporaryDirectory() as tmp:
        root=P(tmp)
        with concurrent.futures.ThreadPoolExecutor(max_workers=12) as ex:
            for i,future in enumerate(concurrent.futures.as_completed([ex.submit(get_member,root,e) for e in MANIFEST]),1):
                future.result()
                if i%10==0 or i==len(MANIFEST):print(f'Fetched {i}/{len(MANIFEST)} pinned members',flush=True)
        build(root)
if __name__=='__main__':main()
