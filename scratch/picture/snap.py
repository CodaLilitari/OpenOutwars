"""snap.py MISSION UPDATES KEYS SEED OUT [ADDRESS]: the original's whole memory at a place in its frame, for some frames (never commit any of it)"""
import sys,struct,zlib; sys.path.insert(0,'/home/claude/openoutwars/tools')
from pathlib import Path
import emulate_game as eg
ZERO=bytes(4096)
class S(eg.Game):
    want=(); out=''; at=0x47A833
    def __init__(s,d,r):
        super().__init__(d,r); s.kept=set(); s.loads=[]
        s.watch(s.at,s.take); s.watch(0x4DD470,lambda:s.loads.append((s.reg('eax'),s.reg('edx'),s.reg('ebx'),s.reg('ecx'))))
    def take(s):
        n=len(s.lines)
        if n not in s.want or n in s.kept: return
        s.kept.add(n); z=zlib.compressobj(1)
        with open(f'{s.out}_{n}.snap','wb') as f:
            count=0
            for lo,hi,_ in s.mu.mem_regions():
                if lo>=0xF0000000: continue
                for a in range(lo,hi+1,1<<20):
                    k=min(1<<20,hi+1-a); d=bytes(s.mu.mem_read(a,k))
                    for o in range(0,k,4096):
                        p=d[o:o+4096]
                        if p!=ZERO: f.write(z.compress(struct.pack('<I',a+o)+p)); count+=1
            f.write(z.compress(struct.pack('<I',0xFFFFFFFF))); f.write(z.flush())
        print(n,count*4//1024,'MB',Path(f'{s.out}_{n}.snap').stat().st_size>>20,'MB packed',[tuple(hex(x) for x in b) for b in s.loads][:2],len(s.loads))
if __name__=='__main__':
    m,ns,keys,seed,out=sys.argv[1:6]; ns=[int(x) for x in ns.split(',')]
    S.want=set(ns); S.out=out
    if len(sys.argv)>6: S.at=int(sys.argv[6],16)
    g=S(Path('/home/claude/ow_game'),eg.Run.new(m,max(ns)+1,keys,int(seed),mouse='aim' in keys)); g.play()
