"""piece.py MISSION UPDATES KEYS SEED: what 0x4E5960 gets of each wreck"""
import sys,struct; sys.path.insert(0,'/home/claude/openoutwars/tools')
from pathlib import Path
import emulate_game as eg
u=struct.unpack_from
class S(eg.Game):
    def __init__(s,d,r):
        super().__init__(d,r); s.watch(0x4E5960,s.parts)
    def parts(s):
        a,n,m,c=s.reg('eax'),s.reg('edx'),s.reg('ebx'),s.reg('ecx'); rd=lambda a,k:bytes(s.mu.mem_read(a,k))
        print('update',len(s.lines),'parts',n,'matrices',hex(m),'context',hex(c)); print('  context matrix',u('<9i',rd(c+0x24,36)),u('<3i',rd(c+0x18,12)))
        root=s.r32(0x12d7780); print('  part at',u('<3i',rd(root+0xEC,12)),'own',u('<9i',rd(root+0xB4,36)),'node',hex(s.r32(root+0x160)),'id',u('<H',rd(s.r32(root+0x160)+2,2)))
        for i in range(min(n,16)):
            e=rd(a+0x20*i,0x20); k=u('<i',e,0x18)[0]; print('  ',i,hex(u('<I',e)[0]),u('<4i',e,4),'matrix',k,u('<12i',rd(m+0x30*k,48)))
if __name__=='__main__':
    m,n,keys,seed=sys.argv[1:5]; g=S(Path('/home/claude/ow_game'),eg.Run.new(m,int(n),keys,int(seed),mouse='aim' in keys)); g.play()
