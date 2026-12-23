#!/bin/bash
# pics.sh [-v]: piccmp over every recording and its kept frames
source /home/claude/scratch/checks/env.sh; cd /tmp/w/pic
for t in recs/fight/*.owtr; do m=$(basename $t _fight5.owtr); [ -f snaps2/${m}_fight_240.snap ] && ./piccmp $1 $t snaps2/${m}_fight 20,90,170,240; done
for t in recs/wild/*.owtr; do m=$(basename $t _wild9.owtr); [ -f snaps2/${m}_wild_220.snap ] && ./piccmp $1 $t snaps2/${m}_wild 60,140,220; done
