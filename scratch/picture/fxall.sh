#!/bin/bash
# fxall.sh: our pools after each update of every recording against the original's
source /home/claude/scratch/checks/env.sh; cd /tmp/w/pic
for t in recs/fight/*.owtr; do m=$(basename $t _fight5.owtr); ./fxours $t > fxo/${m}_fight.txt 2>/dev/null; python3 fxcmp.py fx/${m}_fight.txt fxo/${m}_fight.txt ${1:-3}; done
for t in recs/wild/*.owtr; do m=$(basename $t _wild9.owtr); ./fxours $t > fxo/${m}_wild.txt 2>/dev/null; python3 fxcmp.py fx/${m}_wild.txt fxo/${m}_wild.txt ${1:-3}; done
