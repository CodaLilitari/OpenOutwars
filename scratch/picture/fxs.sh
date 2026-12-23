#!/bin/bash
# fxs.sh KEYS SEED UPDATES: fx.py over all missions
source /home/claude/scratch/checks/env.sh; cd /tmp/w/pic
for m in $(python3 - <<'P'
import os
print(' '.join(sorted({f[:-4] for f in os.listdir('/home/claude/ow_game/misn') if f.lower().endswith('.mis')},key=str.lower)))
P
); do python3 fx.py $m $3 $1 $2 fx/${m}_$1.txt > /dev/null 2>&1; done; echo FXDONE $1
