#!/bin/zsh
# Rebuild the app, then run it for up to $1 seconds with the input script $3
# (see third_party/recomp-toolkit/host/script.h for the syntax), dumping every
# 10th frame (FRAME_EVERY=n to change) to game/analysis/frames-$2 and logging
# to game/analysis/$2.log. Delete frames-* folders when done: they add up fast.
# Example: scripts/run-scripted.sh 120 mission scripts/input/start-mission.txt
W=${0:A:h:h}
SECS=${1:-60}; NAME=${2:-scripted}; SCRIPT=${3:A}
LOG=$W/game/analysis/$NAME.log; FRAMES=$W/game/analysis/frames-$NAME
[[ -f $SCRIPT ]] || { echo "no input script: $3"; exit 1; }
export PATH=/opt/homebrew/opt/rustup/bin:/opt/homebrew/opt/bison/bin:$PATH
cd $W/third_party/recomp-toolkit || exit 1
.venv/bin/python tools/build.py --game-dir $W/game --target app > $W/game/analysis/app.log 2>&1 || { grep -E "error:|FAILED" $W/game/analysis/app.log | head -20; echo BUILD FAILED; exit 1; }
rm -rf $FRAMES; mkdir -p $FRAMES
cd $W/game/build
RECOMP_DUMP_FRAME_EVERY=${FRAME_EVERY:-10} RECOMP_INPUT_SCRIPT=$SCRIPT RECOMP_DUMP_FRAME_DIR=$FRAMES ./DFBHDRecomp.app/Contents/MacOS/DFBHDRecomp > $LOG 2>&1 &
P=$!
for i in $(seq 1 $SECS); do kill -0 $P 2>/dev/null || break; sleep 1; done
kill -TERM $P 2>/dev/null; sleep 2; kill -9 $P 2>/dev/null; wait $P 2>/dev/null
echo "ran ${i}s, $(ls $FRAMES | wc -l | tr -d ' ') frames in $FRAMES"
grep -v "^\s*stack\|host frame\|^qmixer\|mods:\|audio sink\|input-script\] op" $LOG | tail -${4:-40} | cut -c1-250
