source /home/claude/scratch/checks/env.sh; cd /home/claude/openoutwars; mkdir -p /tmp/w/pic/recs/fight /tmp/w/pic/recs/wild
M=$(python3 - <<'P'
import os
print(' '.join(sorted({f[:-4] for f in os.listdir('/home/claude/ow_game/misn') if f.lower().endswith('.mis')},key=str.lower)))
P
)
python3 tools/emulate_game.py record /home/claude/ow_game /tmp/w/pic/recs/fight $M --keys fight --seed 5 --updates 241 --jobs 1
python3 tools/emulate_game.py record /home/claude/ow_game /tmp/w/pic/recs/wild $M --keys wild --seed 9 --updates 221 --jobs 1
python3 tools/emulate_game.py record /home/claude/ow_game /tmp/w/pic/recs Mik01 --keys fight --seed 3 --updates 61 --jobs 1
echo RECSDONE
