source /home/claude/scratch/checks/env.sh; cd /tmp/w/pic; mkdir -p snaps2
for m in $(python3 - <<'P'
import os
print(' '.join(sorted({f[:-4] for f in os.listdir('/home/claude/ow_game/misn') if f.lower().endswith('.mis')},key=str.lower)))
P
); do python3 snap.py $m 20,90,170,240 fight 5 snaps2/${m}_fight 0x47AAA8; python3 snap.py $m 60,140,220 wild 9 snaps2/${m}_wild 0x47AAA8; done; echo SNAPS2DONE
