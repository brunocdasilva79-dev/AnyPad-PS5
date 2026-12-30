#!/bin/sh
# The whole program in simulated time (run_all.c), from start to end. usage: run_all.sh AnyPad.elf
# Each line: what is simulated. A run fails when a report is lost, when something of AnyPad's is
# left behind at the end (reads in the chip, virtual pads, the PS5's credentials) or when it crashes.
set -u
bad=0
mkdir -p build/run_all.d
run() {
 out=$(build/run_all "$1" build/run_all.d $2 2>&1) || { bad=$((bad+1)); printf 'FALHOU: %s\n%s\n' "$2" "$out" | grep -a 'FALHOU\|FAIL\|signal'; return; }
 printf '%-52s %s\n' "$2" "$(printf '%s\n' "$out" | sed -n 's/^delay ([^)]*): \([0-9]*\) reports, average \([0-9]*\) us, .* longest \([0-9]*\) us;.*/\1 sinais, atraso medio \2 us, maior \3 us/p')"
}
run "$1" "stop=60000"                                  # a DS4 as the user's: one report every 5 ms
run "$1" "stop=130000 jitter=2500 page=1000 msg=2000"  # radio jitter, the page open, slow looks at the PS5's log
run "$1" "stop=60000 ov=1"                             # the overlay on, handed over while the DS4 plays
run "$1" "stop=130000 jitter=2500 page=1000 msg=2000 ov=1"
run "$1" "stop=60000 period=4000 jitter=1000"          # 250 a second
run "$1" "stop=60000 period=4000 jitter=1000 ov=1"
run "$1" "stop=60000 period=1000"                      # 1000 a second
run "$1" "stop=60000 period=1000 ov=1"
run "$1" "stop=20000 ov=2"                             # the overlay on, and no payload loader
run "$1" "stop=20000 pad=0 ov=1"
run "$1" "stop=20000 sel=0"                            # a PS5 that refuses select()
run "$1" "stop=20000 sel=2"                            # its signal never comes
run "$1" "stop=20000 sel=3"                            # its signal is always on
run "$1" "stop=20000 pad=0"                            # stopped without a pad
run "$1" "stop=3500"                                   # stopped right after the start
run "$1" "stop=20000 noevent=1"                        # the chip never says "disconnected"
run "$1" "stop=25000 dsoff=15000"                      # the PS5 turns its DualSense off
run "$1" "stop=20000 backlog=3"                        # a PS5 that stopped reading its Bluetooth data
run "$1" "stop=45000 hold=15000"                       # an Xbox pad held still sends nothing: it stays held
run "$1" "crash=20000"                                 # a crash with a pad connected
run "$1" "crash=20000 ov=1"
run "$1" "crash=2000 pad=0"                            # a crash at the start
exit $bad
