#!/bin/sh
# replay-courier-rev.sh REPLAY: courier-hst-rev.raw.xz, 25.6 s of a bench
# call of 2026-12-04 (a U.S. Robotics Courier V.Everything forced to HST,
# ATB1 S27=4 S54=128 S56=224 S58=33, calling a v90d port on a Grandstream
# HT802 with every mode offered): V.22bis at 2400, the caller's XID with
# the USR "HST" set, its DM, HST at 9600 / 450, its upshifts to 12000 and
# 14400 (LN 0x35, 0x36), then at 25.198 s its LN `06 03 14`: the forward
# channel asked for at 9600. The file ends 0.4 s after our switch. Cut
# from the recording's 5.0 to 30.6 s, the heard side G.711 mu-law encoded
# (the call's codec gave linear samples; the replay makes the same
# decisions on both up to the end of the cut).
#
# In the call we granted with an LNA (`07 03`) and stopped our forward
# carrier about 30 ms after its closing flag; the Courier never took that
# LNA: it sent the same LN every 2.5 s, kept its back channel up and never
# trained, nine times in 40 s, and the link died (docs/history/hst-facts.md,
# "Reversal"). The checks (v90m-replay -9 -x -B -H -X -F, the call's
# settings): the XID path and the LN taken as before; the reversal granted
# and the switch made, our forward carrier going on for at least
# HST_REV_HOLD_MS (100) after that LNA's closing flag. Exit 1 on any
# failure.
R=${1:-}
[ $# -eq 1 ] || { echo "usage: test/fixtures/replay-courier-rev.sh REPLAY" >&2; exit 2; }
case $R in /*) ;; *) R=$(pwd)/$R ;; esac
D=$(cd "$(dirname "$0")" && pwd)
tmp=${TMPDIR:-/tmp}/v90m-courier-rev.$$
rm -rf "$tmp"; mkdir -p "$tmp" || exit 1
trap 'rm -rf "$tmp"' EXIT
cd "$tmp" || exit 1
fail=0
bad() { echo "  FAIL: $*"; fail=1; }

xz -dc "$D/courier-hst-rev.raw.xz" > rev.raw || exit 1
"$R" -9 -x -B -H -X -F rev.raw > r.txt || bad "v90m-replay exit $?"
want() { grep -q -- "$1" r.txt || bad "no '$1'"; }
want '^hst-xid: *[0-9]* ms  commit, trigger the caller.s DM$'
want '^hst-xid: *[0-9]* ms  MNP frame in: LN N(SA) 1 code 0x35$'
want '^hst-xid: *[0-9]* ms  MNP frame in: LN N(SA) 2 code 0x36$'
want '^hst-xid: *25198 ms  MNP frame in: LN N(SA) 3 code 0x14$'
want '^hst-xid: *[0-9]* ms  reversal granted: our LNA out$'
want '^hst-xid: *[0-9]* ms  reversal: the switch, our forward carrier stops [0-9]* ms after that LNA$'
held=$(sed -n 's/^hst-xid: *[0-9]* ms  reversal: the switch, our forward carrier stops \([0-9]*\) ms after that LNA$/\1/p' r.txt | head -1)
if [ -n "$held" ] && [ "$held" -ge 100 ] && [ "$held" -le 160 ]; then
    echo "  the caller's 0x14 granted; our forward carrier on for $held ms after the LNA"
else bad "our forward carrier stops ${held:-?} ms after the LNA, want 100 to 160"; fi
want '^HST:   25\.[0-9]* s  rates: 450 bit/s sent, 9600 received$'

[ $fail -eq 0 ] && echo "replay Courier reversal: pass"
[ $fail -eq 0 ] || { echo "REPLAY COURIER REVERSAL FAILED"; cat r.txt | grep -E '^(hst-xid|HST):' | tail -30; exit 1; }
