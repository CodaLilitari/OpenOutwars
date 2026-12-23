import sys,struct; sys.path.insert(0,'/home/claude/openoutwars/tools')
from pathlib import Path
import emulate_game as eg
u=struct.unpack_from
class S(eg.Game):
    def __init__(s,d,r):
        super().__init__(d,r); s.zfiles=[]; s.watch(0x4E59C8,s.zfix); s.watch(0x4DFCE4,s.zwalk); s.watch(0x422170,s.zmodel); s.watch(0x4209A0,s.zlevel); s.znodes=[]
    def zlevel(s): s.zfiles.append(None)
    def zmodel(s): s.zfiles.append(s.reg('eax'))
    def zwalk(s): pass
    def zfix(s): s.znodes.append((len(s.zfiles)-1,s.reg('eax')))
for m in sys.argv[1:]:
    g=S(Path('/home/claude/ow_game'),eg.Run.new(m,1,'fight',5)); g.play()
    base0=g.r32(0x64752c) ; seen=set(); out=open(f'/tmp/w/pic/nums/{m}.txt','w'); rd=lambda a,k:bytes(g.mu.mem_read(a,k)); n=0
    for f,a in g.znodes:
        if (f,a) in seen: continue
        seen.add((f,a)); b=base0 if g.zfiles[f] is None else g.zfiles[f]
        c=g.r32(a+0x10); p=g.r32(a+0xc)
        for i in range(c):
            out.write(f'{f} {p-b:x} {rd(p+0x15,1)[0]>>5}\n'); p+=4*rd(p+2,1)[0]; n+=1
    print(m,len(g.zfiles),'files',n,'polygons'); out.close()
