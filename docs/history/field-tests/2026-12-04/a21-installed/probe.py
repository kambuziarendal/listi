from pathlib import Path
import wave, math, struct, subprocess as sp, runpy, hashlib, json, time,sys
h=runpy.run_path('helper.py');hey,wait,windows=[h[k] for k in ('hey','wait_for','windows')]
d=Path.home()/'A21-sound'
tracks=[('Z tone.wav','First tone',1,220),('A tone.wav','Second tone',2,330)]
def original():
    result={}
    for name,title,num,hz in tracks:
        p=d/name
        attrs=sp.check_output(['listattr','-l',str(p)],text=True)
        result[name]=[p.stat().st_ino,p.stat().st_mtime_ns,hashlib.sha256(p.read_bytes()).hexdigest(),attrs]
    return result
if sys.argv[1]=='open':
    d.mkdir()
    for name,title,num,hz in tracks:
        p=d/name
        with wave.open(str(p),'wb') as f:
            f.setparams((1,2,8000,0,'NONE','none')); f.writeframes(b''.join(struct.pack('<h',int(5000*math.sin(2*math.pi*hz*i/8000))) for i in range(8000)))
        def chunk(key,data):
            return key+struct.pack('<I',len(data))+data+b'\0'*(len(data)%2)
        tags=[(b'IART','A21 Ensemble'),(b'IPRD','A21 Signals'),(b'INAM',title),(b'ITRK',str(num))]
        raw=p.read_bytes()+chunk(b'LIST',b'INFO'+b''.join(chunk(key,v.encode()+b'\0') for key,v in tags))
        p.write_bytes(raw[:4]+struct.pack('<I',len(raw)-8)+raw[8:])
    Path('before.json').write_text(json.dumps(original()))
    sp.Popen(['/boot/system/apps/Listi','--new-window',str(d)],stdin=sp.DEVNULL,stdout=sp.DEVNULL,stderr=sp.DEVNULL)
    wait(lambda:str(d) in windows().values(),'folder open')
    w=next(i for i,p in windows().items() if p==str(d));bar=['MenuBar','of','Window',w]
    i=next(i for i in range(int(hey('count','MenuItem','of',*bar))) if hey('get','Label','of','MenuItem',i,'of',*bar)=='View')
    hey('do','MenuItem','Album view…','of','Menu',i,'of',*bar)
    time.sleep(1)
    print(hey('get','Text','of','View','album status','of','Window','Listi: Album'))
elif sys.argv[1]=='verify':
    now=original(); print(json.dumps(now,indent=2)); assert now==json.loads(Path('before.json').read_text())
    b=(d/'album.m3u8').read_bytes(); expected=('#EXTM3U\n'+''.join(str(d/name)+'\n' for name,*_ in tracks)).encode()
    print('actual',repr(b),'expected',repr(expected));assert b==expected
