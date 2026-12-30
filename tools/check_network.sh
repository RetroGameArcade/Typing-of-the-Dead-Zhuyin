#!/bin/bash
# Network play end to end on one machine (docs/NETWORK.md): two headless `tod` processes, a host and a client, play a lock-step game over
# loopback sockets, each with a debug auto typer for its own slot (TOD_AUTOTYPE=1). Both write a per-frame state digest (TOD_STATE_LOG); the logs and
# the final screenshots must be identical.
#   tools/check_network.sh GAME_DIR TOD_BIN [FRAMES] [PORT]
# Run it from the repository root (the game reads scenes/ and lang/ from the current directory).
set -u
game=$1; bin=$2; frames=${3:-3000}; port=${4:-23480}
dir=$(mktemp -d /tmp/tod-net.XXXXXX)
args="--arcade 1 --seed 7 --frame $frames --width 640 --height 480"
run() {  # run LABEL CLIENT_ENV
    (TOD_AUTOTYPE=1 TOD_STATE_LOG="$dir/$1-host.txt" timeout 300 "$bin" "$game" $args --screenshot "$dir/$1-host.png" --net-host --net-port "$port" >"$dir/$1-host.out" 2>&1 &)
    sleep 1
    env $2 TOD_AUTOTYPE=1 TOD_STATE_LOG="$dir/$1-client.txt" timeout 300 "$bin" "$game" $args --screenshot "$dir/$1-client.png" --net-join "127.0.0.1:$port" >"$dir/$1-client.out" 2>&1
    echo $?
}
status=0
rc=$(run ok X=1)
sleep 2
if [ "$rc" = 0 ] && cmp -s "$dir/ok-host.txt" "$dir/ok-client.txt" && cmp -s "$dir/ok-host.png" "$dir/ok-client.png"; then
    echo "SAME   host and client: $(wc -l < "$dir/ok-host.txt") frames, identical state log and screenshot"
else
    status=1
    echo "DIFFER host and client (client exit $rc): first at frame $(diff "$dir/ok-host.txt" "$dir/ok-client.txt" | sed -n 's/^[<>] \([0-9]*\) .*/\1/p' | head -1)"
fi
echo "files in $dir"
exit $status
