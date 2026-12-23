"""wreck.py MISSION UPDATE KEYS SEED: what 0x4E427C draws in that update"""
import sys,struct; sys.path.insert(0,'/home/claude/openoutwars/tools')
from pathlib import Path
import emulate_game as eg
u=struct.unpack_from
class S(eg.Game):
    def __init__(s,d,r,n):
        super().__init__(d,r); s.n=n; s.watch(0x4E4A6F,s.corners); s.watch(0x4E427C,s.begin); s.watch(0x4E48E8,s.mats)
    def begin(s):
        if len(s.lines)>=s.n-1: print('update',len(s.lines),'list count',s.r32(s.reg('eax')+0x8008))
    def mats(s):
        if len(s.lines)<s.n-1: return
        e=s.reg('esp'); rd=lambda a,k:bytes(s.mu.mem_read(a,k)); ent=s.r32(e+0xe4)
        print(' entry',hex(ent),'life',u('<i',rd(ent,4)),'parts',s.r32(ent+4)); print('  turned back',u('<9i',rd(e+0x90,36))); print('  view',u('<12f',rd(e+0x60,48)))
        print('  offset',u('<24i',rd(ent+0x70,96)))
    def corners(s):
        if len(s.lines)<s.n-1: return
        e=s.reg('esp'); rd=lambda a,k:bytes(s.mu.mem_read(a,k)); p=s.r32(e+0xfc); c=s.r32(e+0xf8)
        print('  part',hex(s.r32(p+0x170)),'where',u('<4i',rd(p+0x174,16)),'eye',u('<3i',rd(c+0x18,12))); print('    corners',u('<24i',rd(e,96)))
if __name__=='__main__':
    m,n,keys,seed=sys.argv[1:5]; g=S(Path('/home/claude/ow_game'),eg.Run.new(m,int(n)+1,keys,int(seed),mouse='aim' in keys),int(n)); g.play()
