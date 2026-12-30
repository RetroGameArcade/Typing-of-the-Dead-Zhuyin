#!/bin/bash
# A network game started by a process that has already played a local game (docs/NETWORK.md). The world is rebuilt when the
# session starts; anything the old game left in statics and globals shows up as a difference in the state logs (or OUT OF SYNC).
#   tools/check_network_after_local.sh GAME_DIR TOD_BIN [FRAMES] [LOCAL_SECONDS] [PORT] [DISPLAY_NUMBER]
# The host (a window in Xephyr) plays a local Arcade chapter with the auto typer for LOCAL_SECONDS, then a fresh guest (a second window) joins.
# Run it from the repository root. Needs Xephyr. The host's log holds the local game first (its frame numbers restart at 0 when the session starts).
set -u
game=$1; bin=$2; frames=${3:-3000}; local_n=${4:-30}; port=${5:-23490}; dn=${6:-661}
dir=$(mktemp -d /tmp/tod-net-after.XXXXXX)
Xephyr ":$dn" -screen 1280x960 -ac >/dev/null 2>&1 & xpid=$!
Xephyr ":$((dn + 1))" -screen 1280x960 -ac >/dev/null 2>&1 & xpid2=$!
sleep 2
DISPLAY=":$dn" TOD_AUTOTYPE=1 TOD_STATE_LOG="$dir/vet.txt" "$bin" "$game" --arcade 1 --seed 7 --net-host --net-port "$port" >"$dir/vet.out" 2>&1 & vpid=$!
sleep "$local_n"
if ! kill -0 $vpid 2>/dev/null; then echo "FAIL   the host exited before the guest joined (see $dir/vet.out)"; kill $xpid $xpid2; exit 1; fi
DISPLAY=":$((dn + 1))" TOD_AUTOTYPE=1 TOD_STATE_LOG="$dir/fresh.txt" timeout 600 "$bin" "$game" --arcade 1 --seed 7 --run-frames "$frames" --net-join "127.0.0.1:$port" >"$dir/fresh.out" 2>&1
frc=$?
sleep 2
kill $vpid $xpid $xpid2 2>/dev/null
awk 'BEGIN{p=-1} {if ($1+0 < p) start=NR; p=$1+0; line[NR]=$0} END{for (i=start?start:1; i<=NR; i++) print line[i]}' "$dir/vet.txt" > "$dir/vet-net.txt"
common=$(awk 'NR==FNR{a[$1]=$0; next} $1>300 && ($1 in a){n++} END{print n+0}' "$dir/vet-net.txt" "$dir/fresh.txt")
bad=$(awk 'NR==FNR{a[$1]=$0; next} $1>300 && ($1 in a) && a[$1]!=$0 {print $1; exit}' "$dir/vet-net.txt" "$dir/fresh.txt")
echo "veteran's local frames before the session: $(( $(wc -l < "$dir/vet.txt") - $(wc -l < "$dir/vet-net.txt") )), common network frames: $common, fresh peer exit $frc"
status=0
if grep -q "OUT OF SYNC" "$dir/vet.out" "$dir/fresh.out"; then status=1; echo "DIFFER OUT OF SYNC reported"; fi
if [ -n "$bad" ]; then status=1; echo "DIFFER first differing frame $bad"; fi
[ "$common" -lt 1000 ] && { status=1; echo "FAIL   too few common frames ($common)"; }
[ $status = 0 ] && echo "SAME   a network game after local play (host played first): identical state logs"
echo "files in $dir"
exit $status
