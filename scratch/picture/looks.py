"""looks.py: what every weapon's shot is drawn with, from the original's own launch"""
import sys,struct; sys.path.insert(0,'/home/claude/openoutwars/tools')
from pathlib import Path
import emulate_projectiles as ep, emulate_unit_load as eul
exe=Path('/home/claude/ow_game/outwars.exe')
f=ep.Shots(exe); e=f.emu; mu=e.mu
log=[]
LOOK={0x41DB04:8,0x43852C:4,0x448E74:4,0x437C80:0,0x417274:8,0x4902BC:8,0x4172FC:0,0x4E7020:4}
def rd(a,k): return bytes(mu.mem_read(a,k))
def un(va):
    e.stubs[va]=None
# replace the stubs by logging and running the real code
import unicorn
from unicorn.x86_const import *
real={}
def hook(mu_,addr,size,user):
    r=[mu_.reg_read(x) for x in (UC_X86_REG_EAX,UC_X86_REG_EDX,UC_X86_REG_EBX,UC_X86_REG_ECX)]
    sp=mu_.reg_read(UC_X86_REG_ESP); st=struct.unpack('<6I',rd(sp+4,24)); log.append((hex(addr),[hex(x) for x in r],[hex(x) for x in st[:2]]))
old=e._stub
def _stub(mu_,addr,size,user):
    if addr in LOOK: return hook(mu_,addr,size,user)
    return old(mu_,addr,size,user)
# rebuild hooks: the emulator keeps calling e._stub bound at registration, so clear the entries and add our own
for va in LOOK:
    e.stubs[va]=lambda: None
    mu.hook_add(eul.UC_HOOK_CODE,hook,begin=va,end=va)
parts=e.alloc(0x174*56)
art=e.alloc(0x400)
for base,k in ((0x64A90C,8),(0x643388,8),(0x657610,8),(0x643264,4),(0x657424,3)):
    for i in range(k): f.put(base+8*i,'<IB',art,4)
s=dict(pos=(1000,2000,3000),turn=(0,0,0),vel=(0,0,0),muzzle=(16,128,16),ang=(100,0,300),scale=30,target=None)
for w in range(40):
    f.clear(); log.clear(); mu.mem_write(parts,bytes(0x174*56)); [f.put(0xF879AC+i*0x14+4,'<I',parts+i*0x174) for i in range(56)]; e.w32(0x64B5E8,1) if hasattr(e,'w32') else None
    s['target']=(1000,9000,3000) if w in ep.GUIDED else None
    if s['target']: f.put(f.target,'<3i',*s['target'])
    n=f.launch(w,s)
    print('W',w,'made',n)
    for l in log: print('   call',l)
    for i,p in enumerate(f.live()):
        d=rd(p,0x44); print('   shot',i,'type',struct.unpack_from('<I',d,0x2C)[0],'look %d mover %d trail %d'%(d[0x41],d[0x43],d[0x42]),'+20 %x +24 %x +28 %x'%struct.unpack_from('<3I',d,0x20))
    for base,stride,count,name in ((0xF86DA4,0x2C,40,'bullet'),(0xF879AC,0x14,56,'solid'),(0xF883AC,0x18,8,'stream'),(0xF8846C,0x7C,24,'ribbon'),(0xF893CC,0x30,15,'flare'),(0xF8991C,0xEC,3,'bolt')):
        for i in range(count):
            d=rd(base+i*stride,stride)
            if d[0] and name=='solid': q=rd(struct.unpack_from('<I',d,4)[0],0x174); print('      part shown %d model %x angles %s at %s'%(q[0xC],struct.unpack_from('<I',q,0x160)[0],struct.unpack_from('<3h',q,0xE4),struct.unpack_from('<3i',q,0xEC)))
            if d[0]: print('   ',name,i,d.hex() if stride<0x60 else (d[:4].hex()+' .. '+d[0x70:].hex() if stride==0x7C else d[:4].hex()+' .. '+d[0xD0:].hex()))
    for i in range(90):
        q=e.r32(0xF87484+4*i)
        if q: print('    lamp of',i,hex(q))
print('BOMBLETS')
f.clear(); log.clear(); mu.mem_write(parts,bytes(0x174*56)); [f.put(0xF879AC+i*0x14+4,'<I',parts+i*0x174) for i in range(56)]
at=e.alloc(16); f.put(at,'<3i',1000,2000,3000)
mu.mem_write(0x1329050,bytes(16*0x7C))
r=e.call(0x4AD57C,eax=at,edx=3,ebx=0); print('returns',r)
def show():
    for l in log: print('   call',l)
    for i,p in enumerate(f.live()):
        d=rd(p,0x44); print('   shot',i,'type',struct.unpack_from('<I',d,0x2C)[0],'look %d mover %d trail %d'%(d[0x41],d[0x43],d[0x42]))
    for base,stride,count,name in ((0xF86DA4,0x2C,40,'bullet'),(0xF879AC,0x14,56,'solid'),(0xF883AC,0x18,8,'stream'),(0xF8846C,0x7C,24,'ribbon'),(0xF893CC,0x30,15,'flare'),(0xF8991C,0xEC,3,'bolt')):
        for i in range(count):
            d=rd(base+i*stride,stride)
            if d[0]:
                if name=='solid': q=rd(struct.unpack_from('<I',d,4)[0],0x174); print('      part shown %d angles %s at %s'%(q[0xC],struct.unpack_from('<3h',q,0xE4),struct.unpack_from('<3i',q,0xEC)))
                print('   ',name,i,d.hex())
    for i in range(90):
        q=e.r32(0xF87484+4*i)
        if q: print('    lamp of',i,hex(q))
show()
print('COMET')
f.clear(); log.clear(); mu.mem_write(parts,bytes(0x174*56)); [f.put(0xF879AC+i*0x14+4,'<I',parts+i*0x174) for i in range(56)]
mu.mem_write(0x1329050,bytes(16*0x7C))
d=e.alloc(0x60); mu.mem_write(d,bytes(0x60)); f.put(d+4,'<3i',0,0,0x9880); f.put(d+0x10,'<h',-300); f.put(d+0x18,'<h',700); f.put(d+0x2C,'<h',0x28); f.put(d+1,'<B',3); f.put(d+0x3A,'<h',240); f.put(d+0x40,'<h',0x7D00)
r=e.call(0x4AA084,eax=d); print('returns',r); show()
print('ONE RIBBON')
f.clear(); [f.put(0xF879AC+i*0x14+4,'<I',parts+i*0x174) for i in range(56)]; s['target']=(1000,9000,3000); f.put(f.target,'<3i',*s['target']); f.launch(3,s)
print(rd(0xF8846C,0x7C).hex()); print('table of ribbons',rd(0x643260,0x40).hex())
