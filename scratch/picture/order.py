import sys; sys.path.insert(0,'/home/claude/openoutwars/tools')
from pathlib import Path
import emulate_game as eg
class S(eg.Game):
    def __init__(s,d,r):
        super().__init__(d,r); s.watch(0x4DFCE4,s.walk); s.watch(0x422170,s.model); s.watch(0x48C6A8,s.load)
        s.world=None; s.out=[]
    def load(s): s.world=s.r32(0) if 0 else None
    def model(s): s.out.append(('model',s.r32(0x12d7370)))
    def walk(s):
        n=s.reg('eax'); s.out.append((s.r32(n+2-0)&0xffff,s.r32(0x12d7370)))
if __name__=='__main__':
    for m in sys.argv[1:]:
        try: g=S(Path('/home/claude/ow_game'),eg.Run.new(m,1,'fight',5)); g.play()
        except Exception as e: print(m,'failed',e); continue
        print(m,' '.join('| '+str(k) if i=='model' else f'{i}:{k}' for i,k in g.out),'end',g.r32(0x12d7370))
