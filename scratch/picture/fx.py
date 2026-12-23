"""fx.py MISSION UPDATES KEYS SEED OUT: what flies and glows in the original after each update (numbers only)"""
import sys,struct; sys.path.insert(0,'/home/claude/openoutwars/tools')
from pathlib import Path
import emulate_game as eg
u=struct.unpack_from
class S(eg.Game):
    out=None; last=-1
    def __init__(s,d,r):
        super().__init__(d,r); s.watch(0x47AAA8,s.take); s.calls=[]
        s.watch(0x431EC8,s.cloud); s.watch(0x433B54,s.chips); s.watch(0x4E7020,s.lamp); s.watch(0x4E4B08,s.wreck)
    def back(s,k): return s.r32(s.reg('esp')+4*k)
    def cloud(s):
        by=s.back(0); via=''
        if 0x431E0C<=by<0x431EC8:
            via='v' if by<0x431E54 else 'b'
            sp=s.reg('esp')
            for k in range(1,24):
                x=s.r32(sp+4*k)
                if 0x401000<=x<0x520000 and s.r8(x-5)==0xE8 and (x+s.i32(x-4))&0xFFFFFFFF in(0x431E0C,0x431E54): by=x; break
        s.calls.append('C %s%x at %d %d %d size %d kind %d\n'%((via,by)+s.at(s.reg('eax'))+(s.reg('edx')&0xFFFF,s.reg('ebx')&0xFF)))
    def chips(s): s.calls.append('c %x at %d %d %d count %d type %d\n'%((s.back(0),)+s.at(s.reg('ebx'))+(s.reg('eax'),s.reg('edx'))))
    def lamp(s): s.calls.append('l %x at %d %d %d on %d reach %d bright %d\n'%((s.back(0),)+s.at(s.reg('eax'))+(s.reg('edx'),s.reg('ebx'),s.reg('ecx'))))
    def wreck(s): s.calls.append('g %x at %d %d %d up %d for %d\n'%((s.back(0),)+s.at(s.reg('edx'))+(s.i32_of('ebx'),s.i32_of('ecx'))))
    def at(s,p): return struct.unpack('<3i',bytes(s.mu.mem_read(p,12))) if p else (0,0,0)
    def take(s):
        n=len(s.lines)
        if n==s.last: return
        s.last=n; w=s.out.write; rd=lambda a,k:bytes(s.mu.mem_read(a,k)); w(f'U {n}\n'); [w(c) for c in s.calls]; s.calls=[]
        d=rd(0x6488F8,0x12C0)
        for i in range(100):
            o=i*0x30
            if not d[o]: continue
            kind=(u('<I',d,o+0xC)[0]-0x649BB8)//0x18; lamp=u('<I',d,o+0x2C)[0]; lamp=(lamp-0x1329050)//0x7C if lamp else -1
            w('P %d size %d grow %d loops %d count %d frame %d kind %d at %d %d %d by %d %d %d lamp %d own %d\n'%((i,u('<H',d,o+4)[0],u('<h',d,o+6)[0],d[o+8],d[o+9],d[o+10],kind)+u('<6i',d,o+0x10)+(lamp,d[o+1])))
        d=rd(0x64A950,20*0x24)
        for i in range(20):
            o=i*0x24
            if u('<i',d,o+0x1C)[0]<=0: continue
            w('I %d at %d %d %d by %d %d %d frame %d life %d type %d\n'%((i,)+u('<6i',d,o)+(d[o+0x18],)+u('<2i',d,o+0x1C)))
        d=rd(0x1329050,16*0x7C)
        for i in range(16):
            o=i*0x7C
            if not u('<I',d,o+4)[0]: continue
            w('L %d kind %d on %d at %d %d %d shine %d %d %d reach %d rgb %x\n'%((i,d[o],u('<i',d,o+8)[0])+u('<3i',d,o+0x14)+u('<3i',d,o+0x48)+u('<i',d,o+0x44)+u('<I',d,o+0x10)))
        d=rd(0xF86DA4,0x28*0x2C)
        for i in range(0x28):
            o=i*0x2C
            if not d[o]: continue
            a,b=u('<2I',d,o+4); w('B %d from %d %d %d to %d %d %d rgb %d %d %d kind %d frame %d wide %d\n'%((i,)+s.at(a)+s.at(b)+tuple(d[o+12:o+15])+u('<3b',d,o+0x28)))
        d=rd(0xF893CC,0xF*0x30)
        for i in range(0xF):
            o=i*0x30
            if not d[o]: continue
            w('F %d at %d %d %d rgb %d %d %d kind %d frame %d wide %d high %d grow %d any %d\n'%((i,)+s.at(u('<I',d,o+8)[0])+tuple(d[o+12:o+15])+u('<2b',d,o+0x28)+u('<2h',d,o+0x2A)+u('<bB',d,o+0x2E)))
        d=rd(0xF883AC,8*0x18)
        for i in range(8):
            o=i*0x18
            if not d[o]: continue
            a,b=u('<2I',d,o+4); w('S %d any %d from %d %d %d to %d %d %d count %d kind %d up %d\n'%((i,d[o+1])+s.at(a)+s.at(b)+u('<i',d,o+0xC)+u('<b',d,o+0x10)+u('<b',d,o+0x14)))
        d=rd(0xF8846C,0x18*0x7C)
        for i in range(0x18):
            o=i*0x7C
            if not d[o]: continue
            w('R %d state %d parts %d %d %d points'%((i,)+u('<4b',d,o))+' %d'*27%u('<27i',d,o+4)+' z %d turn %d %d wide %d kind %d\n'%(u('<b',d,o+0x70)+u('<2h',d,o+0x72)+u('<2b',d,o+0x76)))
        for name,base,count,on in (('Z',0xF8991C,3,True),('T',0xA03CE0,4,any(rd(0xA039B0,8)))):
            d=rd(base,count*0xEC)
            for i in range(count):
                o=i*0xEC
                if not d[o] or not on: continue
                w(f'{name} {i} points'+' %d'*51%u('<51i',d,o+4)+' wide %d kind %d\n'%(u('<h',d,o+0xD6)+u('<b',d,o+0xD8)))
        d=rd(0x12D7784,4*0x2B0)
        for i in range(4):
            o=i*0x2B0
            if not u('<I',d,o)[0]: continue
            k=u('<i',d,o+4)[0]
            w('G %d age %d of %d parts %d by'%((i,)+u('<2i',d,o+8)+(k,))+' %d'*24%u('<24i',d,o+0x10)+' at'+' %d'*24%u('<24i',d,o+0x70)+' where'+''.join(' %d,%d,%d,%d'%u('<4i',d,o+0x174+0x14*j) for j in range(min(k,16)))+'\n')
        d=rd(0xF879AC,56*0x14); models=u('<24I',rd(0x6571F0,96))
        for i in range(56):
            if not d[i*0x14]: continue
            q=rd(u('<I',d,i*0x14+4)[0],0x174); m=u('<I',q,0x160)[0]
            w('D %d shown %d model %d at %d %d %d turned %d %d %d still %d\n'%((i,u('<i',q,0xC)[0],models.index(m) if m in models else -1)+u('<3i',q,0xEC)+u('<3h',q,0xE4)+(d[i*0x14+1],)))
        k=u('<h',rd(0x7210D0,2))[0]; d=rd(0x721158,max(k,1)*0x94)
        w('K %d'%k+''.join(' %d'%(d[i*0x94+0x90]+2*d[i*0x94+0x91]) for i in range(k))+'\n')
        if n==1:
            for i in range(k): w('k %d %s %s\n'%(i,' '.join(str(x) for x in u('<5i',d,i*0x94)),d[i*0x94+0x18:i*0x94+0x8C].hex()))
            for name,base,stride,count in (('particles',0x649BB8,0x18,30),('impacts',0x64A90C,8,8),('flares',0x643388,8,8),('beams',0x657610,8,8),('ribbons',0x643264,8,4),('bolts',0x657424,8,2)):
                d=rd(base,stride*count)
                for i in range(count):
                    p=u('<I',d,i*stride)[0]; k=d[i*stride+(0xD if stride==0x18 else 4)]
                    if p: w('A %s %d %s frames'%(name,i,d[i*stride+4:i*stride+stride].hex())+''.join(' %d,%d,%d,%d,%d'%u('<4BH',rd(p+8*j,8)) for j in range(k))+'\n')
if __name__=='__main__':
    m,n,keys,seed,out=sys.argv[1:6]
    S.out=open(out,'w')
    g=S(Path('/home/claude/ow_game'),eg.Run.new(m,int(n),keys,int(seed),mouse='aim' in keys)); g.play(); S.out.close()
