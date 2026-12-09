#!/bin/sh
# replay-courier-ans.sh HST_CALL_REPLAY: courier-hst-ans.raw.xz, the first
# 17.7 s of a bench call of 2026-12-09 (hstcall4-we-call-1, on c5429e9):
# a v90d port calling a U.S. Robotics Courier V.Everything forced to HST
# (ATB1 S27=4 S54=128 S56=224 S58=33) through a Grandstream HT802. V.22bis
# at 2400, our XID with the USR "HST" set, the Courier's response, our DM,
# HST at 450 / 9600, the Courier's LTs 1 (6.18 s) and 2 to 4 (7.18 to
# 7.23 s), its 16-slot ring from N(S) 0xB0 (8.71 to 9.37 s), its data; at
# 16.78 s its switch by marks to 12000, 21 ms after our LN 0x35's closing
# flag, with no LNA; from 17.65 s its training for our 0x25. The heard side
# G.711 mu-law encoded (the call's codec gave linear samples), our sent
# side as sent.
#
# In the call our receiver, armed for the switch only at the Courier's
# LNA, never followed it: every frame was lost until we asked 0x25 0.9 s
# later and the Courier trained for 1.3 s (the same in every call to or
# from it, hstcall2 to 4; docs/history/hst-facts.md `Rate changes`).
#
# The checks (tools/hst_call_replay.c, our caller open loop on the heard
# side): our XID out, the Courier's in, our DM; HST at 450 / 9600; our
# first frame on the back channel the confirming LA `05 00 08`, then
# `05 01 08` for its LT 1; its LTs 2 to 4 acknowledged (`05 04 08`) within
# 0.3 s of the last; no LA of ours repeated before its ring; our 0x35 out
# before 16.78 s and our receiver at 12000 by 17.0 s, no 0x25. Exit 1 on
# any failure.
R=${1:-}
[ $# -eq 1 ] || { echo "usage: test/fixtures/replay-courier-ans.sh HST_CALL_REPLAY" >&2; exit 2; }
case $R in /*) ;; *) R=$(pwd)/$R ;; esac
D=$(cd "$(dirname "$0")" && pwd)
tmp=${TMPDIR:-/tmp}/v90m-courier-ans.$$
rm -rf "$tmp"; mkdir -p "$tmp" || exit 1
trap 'rm -rf "$tmp"' EXIT
cd "$tmp" || exit 1
fail=0
bad() { echo "  FAIL: $*"; fail=1; }

xz -dc "$D/courier-hst-ans.raw.xz" > ans.raw || exit 1
"$R" ans.raw > r.txt || bad "hst-call-replay exit $?"
want() { grep -q -- "$1" r.txt || bad "no '$1'"; }
want '^ *[0-9]* tx  *[0-9]* ok : 03 bf 82 80'   # bench test C: our XID with P set
want '^ *[0-9]* rx  *[0-9]* ok : 03 af 82 80'
want '^ *[0-9]* tx   4 ok : 01 0f$'
want '^ *[0-9]* rates tx 450 rx 9600$'
# our frames from the switch to HST on, in order
sed -n '/rates tx 450 rx 9600/,$p' r.txt | sed -n 's/^ *\([0-9]*\) tx  *[0-9]* ok : \(.*\)$/\1 \2/p' > tx.txt
first=$(sed -n 1p tx.txt | cut -d' ' -f2-)
second=$(sed -n 2p tx.txt | cut -d' ' -f2-)
if [ "$first" = "05 00 08" ] && [ "$second" = "05 01 08" ]; then
    echo "  our first LA the confirming one (05 00 08), then 05 01 08 for its LT 1"
else bad "our first frames after the switch '$first', '$second'; want '05 00 08', '05 01 08'"; fi
lt4=$(sed -n 's/^ *\([0-9]*\) rx  *[0-9]* ok : 04 04 .*/\1/p' r.txt | head -1)
la4=$(sed -n 's/^\([0-9]*\) 05 04 08$/\1/p' tx.txt | head -1)
if [ -n "$lt4" ] && [ -n "$la4" ] && [ $((la4 - lt4)) -ge 0 ] && [ $((la4 - lt4)) -le 300 ]; then
    echo "  its LT 4 at $lt4 ms acknowledged at $la4 ms"
else bad "its LT 4 at ${lt4:-?} ms, our LA 05 04 08 at ${la4:-?} ms; want within 300 ms"; fi
reps=$(awk '$1 < 8000' tx.txt | grep ' 05 ' | cut -d' ' -f2- | uniq -d | wc -l)
[ "$reps" -eq 0 ] || bad "$reps LAs of ours repeated before its ring"
ln35=$(sed -n 's/^\([0-9]*\) 06 [0-9a-f][0-9a-f] 35$/\1/p' tx.txt | head -1)
up=$(sed -n 's/^ *\([0-9]*\) rates tx 450 rx 12000$/\1/p' r.txt | head -1)
if [ -n "$ln35" ] && [ "$ln35" -lt 16776 ] && [ -n "$up" ] && [ "$up" -ge 16776 ] && [ "$up" -le 17000 ]; then
    echo "  our 0x35 at $ln35 ms; its switch by marks followed: RATES rx 12000 at $up ms"
else bad "our 0x35 at ${ln35:-?} ms, RATES rx 12000 at ${up:-?} ms; want the 0x35 before 16776 and RATES 16776..17000"; fi
grep -q ' 06 [0-9a-f][0-9a-f] 25$' tx.txt && bad "our 0x25 sent: the switch not followed"

[ $fail -eq 0 ] && echo "replay Courier answering: pass"
[ $fail -eq 0 ] || { echo "REPLAY COURIER ANSWERING FAILED"; cat r.txt; exit 1; }
