#!/bin/zsh
# Rebuild the app and run it for up to $1 seconds (default 60), logging to game/analysis/$2.log.
W=${0:A:h:h}
SECS=${1:-60}; LOG=$W/game/analysis/${2:-run}.log
export PATH=/opt/homebrew/opt/rustup/bin:/opt/homebrew/opt/bison/bin:$PATH
cd $W/third_party/recomp-toolkit || exit 1
.venv/bin/python tools/build.py --game-dir $W/game --target app > $W/game/analysis/app.log 2>&1 || { grep -E "error:|FAILED" $W/game/analysis/app.log | head -20; echo BUILD FAILED; exit 1; }
cd $W/game/build
./DFBHDRecomp.app/Contents/MacOS/DFBHDRecomp > $LOG 2>&1 &
P=$!
for i in $(seq 1 $SECS); do kill -0 $P 2>/dev/null || break; sleep 1; done
kill -TERM $P 2>/dev/null; sleep 2; kill -9 $P 2>/dev/null; wait $P 2>/dev/null
echo "ran ${i}s"
grep -v "^\s*stack\|host frame\|^qmixer\|mods:" $LOG | tail -${3:-40} | cut -c1-220
