"""marks.py MISSION UPDATE KEYS SEED: where the four marks are after that update"""
import sys,struct; sys.path.insert(0,'/home/claude/openoutwars/tools')
from pathlib import Path
import emulate_game as eg
u=struct.unpack_from
class S(eg.Game):
    def __init__(s,d,r,n):
        super().__init__(d,r); s.zn=n; s.watch(0x433DC0,lambda:s.zput('burst')); s.watch(0x47AAA8,s.zshow)
    def zput(s,w):
        rd=lambda a,k:bytes(s.mu.mem_read(a,k)); a=s.reg('eax'); print('update',len(s.lines)+1,w,'from',hex(s.r32(s.reg('esp'))),u('<3i',rd(a,12)))
    def zshow(s):
        if len(s.lines)!=s.zn: return
        rd=lambda a,k:bytes(s.mu.mem_read(a,k))
        for a in (0x64ac20,0x64ac24,0x64ac2c,0x64ac30):
            p=s.r32(a)
            if p: print('after',s.zn,hex(a),'shown',s.r32(p+0xC),'at',u('<3i',rd(p+0xEC,12)),'eye',u('<3i',rd(p+0x18,12)),'own',u('<9i',rd(p+0xB4,36)),'angles',u('<3h',rd(p+0xE4,6)))
m,n,keys,seed=sys.argv[1:5]; g=S(Path('/home/claude/ow_game'),eg.Run.new(m,int(n)+1,keys,int(seed),mouse='aim' in keys),int(n)); g.play()
