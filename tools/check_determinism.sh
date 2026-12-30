#!/bin/sh
# Lock-step check for the network layer: the simulation must be a function of the inputs alone (docs/NETWORK-DETERMINISM.md).
#   tools/check_determinism.sh GAME_DIR RECORD_BIN [REPLAY_BIN ...] [-- FRAMES]
# RECORD_BIN plays a two-typist Arcade game (TOD_AUTOTYPE=2) and records every SetInput call; each REPLAY_BIN (default: RECORD_BIN
# again) feeds the recording back, and its per-frame state digest (frame, mode, rand state, players, task list, every draw matrix
# bit, HUD sprites) is compared with the recorded run. Prints the first differing frame. A binary built for another CPU / compiler
# setting (-march=native, ARM) is the interesting REPLAY_BIN.
set -u
game=$1; record=$2; shift 2
frames=20000
replays=
while [ $# -gt 0 ]; do
    if [ "$1" = "--" ]; then frames=$2; break; fi
    replays="$replays $1"; shift
done
[ -n "$replays" ] || replays=$record
dir=$(mktemp -d /tmp/tod-det.XXXXXX)
args="--arcade 1 --seed 7 --screenshot $dir/shot.png --frame $frames --width 640 --height 480"
env TOD_AUTOTYPE=2 TOD_INPUT_LOG="$dir/inputs.txt" TOD_STATE_LOG="$dir/record.txt" "$record" "$game" $args >/dev/null 2>&1
echo "recorded $(wc -l < "$dir/record.txt") frames with $record"
status=0
n=0
for bin in $replays; do
    n=$((n + 1))
    env TOD_INPUT_REPLAY="$dir/inputs.txt" TOD_STATE_LOG="$dir/replay$n.txt" "$bin" "$game" $args >/dev/null 2>&1
    if cmp -s "$dir/record.txt" "$dir/replay$n.txt"; then
        echo "SAME   $bin"
    else
        status=1
        echo "DIFFER $bin: first at frame $(diff "$dir/record.txt" "$dir/replay$n.txt" | sed -n 's/^[<>] \([0-9]*\) .*/\1/p' | head -1)"
        diff "$dir/record.txt" "$dir/replay$n.txt" | sed -n 2p
        diff "$dir/record.txt" "$dir/replay$n.txt" | grep '^>' | sed -n 1p
    fi
done
echo "files in $dir"
exit $status
