source /home/claude/scratch/checks/env.sh; cd /tmp/w/pic; mkdir -p snaps
for m in $(python3 - <<'P'
import os
print(' '.join(sorted({f[:-4] for f in os.listdir('/home/claude/ow_game/misn') if f.lower().endswith('.mis')},key=str.lower)))
P
); do python3 snap.py $m 20,90,170,240 fight 5 snaps/${m}_fight; python3 snap.py $m 60,140,220 wild 9 snaps/${m}_wild; done; echo SNAPSDONE
