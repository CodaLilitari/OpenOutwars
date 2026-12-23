"""grab.py MISSION UPDATES KEYS SEED OUT: what the original's buckets_draw gets and makes, for some frames (never commit any of it)"""
import sys,struct,collections; sys.path.insert(0,'/home/claude/openoutwars/tools')
from pathlib import Path
import emulate_game as eg
class G(eg.Game):
    want=(); out=''
    def __init__(s,d,r):
        super().__init__(d,r); s.on=False; s.watch(0x47AAA8,s.begin); s.watch(0x4F9FC4,s.packet); s.watch(0x47AAB4,s.end)
    def rd(s,a,n): return bytes(s.mu.mem_read(a,n))
    def begin(s):
        s.on=len(s.lines) in s.want
        if s.on: s.packets=[]; s.tiles0=None
    def packet(s):
        if not s.on: return
        if s.tiles0 is None:
            s.target=s.r32(0x1329B14); s.pitch=s.r32(0x13FAE50); s.tiles0=s.rd(0x13A6DC8,0x54000); s.before=s.rd(s.target,s.pitch*480)
        p=s.reg('eax'); h=s.rd(p,8); k=h[7]&0xFD; n=h[6]
        size={0xA0:0x78+8*n,0x90:0x48+8*n,0xB0:8+8*n}.get(k,0x40)
        s.packets.append(s.rd(p,size))
    def end(s):
        if not s.on: return
        after=s.rd(s.target,s.pitch*480); ids=set()
        for p in s.packets:
            k=p[7]&0xFD
            if k==0xA0 and p[4]&1: ids.add(struct.unpack_from('<H',p,0xC)[0])
            if k==0x90: ids.add(struct.unpack_from('<I',p,0x44)[0]&0xFFF)
            if k in(0x7C,): ids.add(struct.unpack_from('<I',p,0x14)[0]&0xFFF)
        with open(f'{s.out}_{len(s.lines)}.bin','wb') as f:
            w=lambda *a:f.write(struct.pack('<%dI'%len(a),*a))
            w(0x46525750,s.pitch,len(s.packets),len(ids),s.r32(0x13A5470),s.r32(0x13A5474))
            view=[s.r32(s.r32(0x13FAF5C)+4*i) for i in range(17)]; w(*view[9:13]); print('view',view[:13])
            f.write(s.before); f.write(after); f.write(s.tiles0)
            f.write(s.rd(0x1329050,16*0x7C))
            for i in sorted(ids):
                t=[s.r32(0x12888F8+i*0x30+4*j) for j in range(12)]
                print('texture',i,[hex(x) for x in t]) if len(ids)<4 else None
                w(i,t[1],t[2],t[4],t[5],t[11]); f.write(s.rd(t[0],t[1]*t[2])); f.write(s.rd(t[3]-0x2000,0x4000))
            for p in s.packets: w(len(p)); f.write(p)
        print(len(s.lines),collections.Counter(hex(p[7]) for p in s.packets),'textures',len(ids),'pitch',s.pitch)
        s.on=False
if __name__=='__main__':
    m,ns,keys,seed,out=sys.argv[1:6]; ns=[int(x) for x in ns.split(',')]
    G.want=set(ns); G.out=out
    g=G(Path('/home/claude/ow_game'),eg.Run.new(m,max(ns)+1,keys,int(seed),mouse='aim' in keys)); g.play()
