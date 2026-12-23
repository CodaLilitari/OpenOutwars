#!/bin/bash
# go.sh: build the engine and the programs for the picture
source /home/claude/scratch/checks/env.sh
cd /home/claude/oo-build/full && ninja libow_standalone_core.a > /tmp/w/pic/ninja.txt 2>&1 || { grep -E "error|warning:" /tmp/w/pic/ninja.txt | head -20; exit 1; }
/tmp/w/pic/mkp.sh drawcmp || exit 1
