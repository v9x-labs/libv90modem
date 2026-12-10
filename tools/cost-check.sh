#!/bin/sh
# make cost-check: every cost-* target's ARM instruction counts (armv5,
# under qemu) against the stored ones in test/golden/costs.txt. Run once
# per phase (make verify-phase runs it), not per commit: about half an hour
# with the fast counter.
#
#   tools/cost-check.sh check    count, compare; exit 1 when a count is over
#                                its stored value by more than 1 %
#   tools/cost-check.sh record   count, write test/golden/costs.txt
#   tools/cost-check.sh agree    count with both counters (tools/armcount.sh),
#                                print each count's difference
#
# check and record count with COUNTER (default qprof, the fast one) only
# when its agreement with the official count holds: first cost-v42 and
# cost-bell (whole runs and runs split at a mark) are counted both ways,
# and qprof is used if every difference is within 10 ppm of the official
# count (both benches are clock-free: their counts agree to the
# instruction, but Bell's start-up ones, which differ by some tens with the
# environment's size); otherwise everything is counted with COUNTER=qemu, the official
# count (slow: hours). Each target builds in build/cost-check/<target>;
# the counts go to build/cost-check/costs.txt, the comparison to stdout.
#
#   A5=<armv5 arm-linux-gcc>   default ../toolchains/armv5-eabi--uclibc--*
#   TARGETS="v42 hst ..."      a subset (check: only those are compared)
#   COUNTER=qemu|qprof         force a counter (no agreement probe)
#   JOBS=4                     make -j for each target
#
# A count lower than its stored value by more than 1 % is reported, not
# failed: record the new values with the change that explains them, and
# say so in its commit (test/golden/costs.txt's lines are the proof).
set -u
ROOT=$(cd "$(dirname "$0")/.." && pwd)
cd "$ROOT" || exit 1
unset MAKEFLAGS MFLAGS MAKELEVEL BUILD
TMPDIR=${TMPDIR:-$ROOT/build/tmp}; export TMPDIR
mkdir -p "$TMPDIR" || exit 1
mode=${1:-}
case $mode in check|record|agree) ;; *) echo "usage: tools/cost-check.sh check|record|agree" >&2; exit 2 ;; esac
A5=${A5:-$(ls -d "$ROOT"/../toolchains/armv5-eabi--uclibc--*/bin/arm-linux-gcc 2>/dev/null | head -1)}
[ -n "$A5" ] && [ -x "$A5" ] || { echo "cost-check: no armv5 compiler (A5=$A5)"; exit 1; }
ALL="x2 k56 v34 v90a v90c v92c v92a bell hst hst-fwd hst-back v42 x2-v42 spec"
TARGETS=${TARGETS:-$ALL}
JOBS=${JOBS:-4}
GOLD=$ROOT/test/golden/costs.txt
W=$ROOT/build/cost-check
mkdir -p "$W" || exit 1

# metrics TARGET < its output: "name count" lines, one per count kept
metrics() {
    case $1 in
    x2)  sed -n 's/^x2 data mode: \([0-9]*\) ARM.*/x2 \1/p; s/^V\.90 data mode: \([0-9]*\) ARM.*/v90 \1/p' ;;
    k56) sed -n 's/^k56 data mode: \([0-9]*\) ARM.*/k56 \1/p' ;;
    v34) sed -n 's/^V\.34 data mode: \([0-9]*\) ARM.*/v34 \1/p; s/^V\.90 data mode: \([0-9]*\) ARM.*/v90.s10 \1/p
                 s/^V\.34 data mode, the echo search on: \([0-9]*\) ARM.*/v34.srch \1/p
                 s/^V\.34 data mode, the echo search on, our echo moved [0-9]* samples.*: \([0-9]*\) ARM.*/v34.find \1/p' ;;
    v90a) sed -n 's/^V\.90 downstream receiver, \([0-9]*\) ppm: data mode \([0-9]*\) ARM.*Sd and TRN1d (0\.7 s) \([0-9]*\)$/v90a.\1ppm \2\
v90a.\1ppm.train \3/p' ;;
    v90c) sed -n 's/^V\.90 caller, \([0-9]*\) ppm: data mode \([0-9]*\) ARM.*/v90c.\1ppm \2/p' ;;
    v92c) sed -n 's/^V\.92 caller, \([0-9]*\) ppm: data mode \([0-9]*\) ARM.*/v92c.\1ppm \2/p' ;;
    v92a) sed -n 's/^V\.92 answering, PCM upstream: data mode \([0-9]*\) ARM.*/v92a \1/p' ;;
    bell) sed -n 's/^Bell \([0-9A]*\) caller: \([0-9]*\) ARM instructions to data mode, \([0-9]*\) in its first second.*/bell\1.start \2\
bell\1 \3/p' ;;
    # (cost-hst's 0x3R line is made of these and cost-hst-fwd's counts)
    hst) sed -n 's/^cost-hst: holding forward .* (\([0-9]*\) ARM.*/hst.fwdhold \1/p
                 s/^cost-hst: holding back .* (\([0-9]*\) ARM.*/hst.backhold \1/p' ;;
    hst-fwd) sed -n 's/^HST forward receiver, 14400 data mode: \([0-9]*\) ARM.*/hstfwd.frx \1/p
                     s/^HST forward receiver, a switch by marks.*: \([0-9]*\) ARM instructions, .*/hstfwd.switch20ms \1/p' ;;
    hst-back) sed -n 's/^HST two back receivers, one band-pass, the caller at \([0-9]*\): \([0-9]*\) ARM.*/hstback.rx\1 \2/p
                      s/^HST back-channel detector, the caller at \([0-9]*\): \([0-9]*\) ARM.*/hstback.det\1 \2/p' ;;
    v42) sed -n 's/^V\.42, no compression: \([0-9]*\) ARM.*/v42.none \1/p
                 s/^V\.42, V\.42 bis: \([0-9]*\) ARM.*/v42.bis \1/p
                 s/^V\.42, V\.44: \([0-9]*\) ARM.*/v42.v44 \1/p' ;;
    x2-v42) sed -n 's/^x2 data mode at \([0-9]*\), V\.42 \([a-z0-9]*\): \([0-9]*\) ARM.*/x2v42.\1.\2 \3/p' ;;
    spec) sed -n 's/^Spectrogram: \([0-9]*\) ARM.*/spec \1/p' ;;
    esac
}
# how many counts each target gives
want() {
    case $1 in
    k56|v92a|spec) echo 1 ;; x2|v90c|v92c|hst|hst-fwd) echo 2 ;; v42) echo 3 ;;
    v34|v90a|bell|hst-back) echo 4 ;; x2-v42) echo 6 ;; *) echo 0 ;;
    esac
}

# count COUNTER OUT TARGETS...: run each target, its counts to OUT
count() {
    cn=$1; out=$2; shift 2
    : > "$out"
    for t in "$@"; do
        b=build/cost-check/$t
        log=$W/$t.$cn.log
        make -s -j"$JOBS" ARM_CC="$A5" BUILD=$b COUNTER="$cn" COST_TICKS=0 "cost-$t" > "$log" 2>&1 \
            || { echo "cost-check: make cost-$t COUNTER=$cn failed ($log)"; tail -5 "$log"; return 1; }
        m=$(metrics "$t" < "$log")
        n=$(printf '%s\n' "$m" | grep -c .)
        [ "$n" = "$(want "$t")" ] || { echo "cost-check: cost-$t gave $n counts, not $(want "$t") ($log)"; return 1; }
        printf '%s\n' "$m" >> "$out"
    done
}

# compare A B: each count of B against A's: "name a b ppm", the worst |ppm|
# last as "worst PPM"
compare_ppm() {
    awk 'NR == FNR { a[$1] = $2; next }
         ($1 in a) { d = $2 - a[$1]; p = a[$1] ? d * 1e6 / a[$1] : 0
                     printf "%-22s %12d %12d %+7d %+8.2f ppm\n", $1, a[$1], $2, d, p
                     if (p < 0) p = -p; if (p > w) w = p }
         END { printf "worst %.2f\n", w }' "$1" "$2"
}

# the counter: forced, or qprof when the probe agrees with the official one
probe() {
    count qemu "$W/probe.qemu" v42 bell || return 1
    count qprof "$W/probe.qprof" v42 bell || return 1
    compare_ppm "$W/probe.qemu" "$W/probe.qprof" > "$W/probe.cmp"
    cat "$W/probe.cmp"
    awk '/^worst/ { exit !($2 <= 10) }' "$W/probe.cmp"
}

case $mode in
agree)
    count qemu "$W/agree.qemu" $TARGETS || exit 1
    count qprof "$W/agree.qprof" $TARGETS || exit 1
    echo "name                         official        qprof    diff"
    compare_ppm "$W/agree.qemu" "$W/agree.qprof"
    exit 0 ;;
esac

if [ -n "${COUNTER:-}" ]; then cn=$COUNTER; echo "cost-check: COUNTER=$cn (forced)"
elif probe > "$W/probe.log" 2>&1; then cn=qprof; echo "cost-check: qprof agrees with the official count ($(sed -n 's/^worst \(.*\)/\1/p' "$W/probe.cmp") ppm at worst over cost-v42 and cost-bell): COUNTER=qprof"
else cn=qemu; echo "cost-check: qprof does not agree with the official count ($W/probe.log): COUNTER=qemu"; cat "$W/probe.log"; fi
count "$cn" "$W/costs.txt" $TARGETS || exit 1

if [ "$mode" = record ]; then
    names=$(cut -d' ' -f1 "$W/costs.txt")
    {
        echo "# ARM instructions of each cost-* count (tools/cost-check.sh; make cost-check"
        echo "# compares, +1 % allowed). armv5 uClibc gcc $("$A5" -dumpversion), $(qemu-arm-static --version | head -1 | sed 's/ *(.*//')."
        # the targets not counted now keep their stored lines
        [ -f "$GOLD" ] && grep -v '^#' "$GOLD" | while read -r n v; do
            printf '%s\n' "$names" | grep -qx "$n" || echo "$n $v"; done
        cat "$W/costs.txt"
    } > "$W/costs.new"
    { grep '^#' "$W/costs.new"; grep -v '^#' "$W/costs.new" | sort; } > "$GOLD"
    echo "cost-check: $(grep -vc '^#' "$GOLD") counts in test/golden/costs.txt"
    exit 0
fi

[ -f "$GOLD" ] || { echo "cost-check: no test/golden/costs.txt (tools/cost-check.sh record)"; exit 1; }
awk 'NR == FNR { if ($1 !~ /^#/) a[$1] = $2; next }
     { n++
       if (!($1 in a)) { printf "%-22s %12s %12d  NEW (not in costs.txt)\n", $1, "-", $2; bad++; next }
       p = ($2 - a[$1]) * 100 / a[$1]
       s = $2 * 100 > a[$1] * 101 ? "OVER" : $2 * 100 < a[$1] * 99 ? "lower" : "ok"
       if (s == "OVER") bad++
       if (s == "lower") low++
       printf "%-22s %12d %12d %+7.2f %%  %s\n", $1, a[$1], $2, p, s }
     END { if (bad) { printf "COST-CHECK FAILED: %d of %d counts over +1 %% or not stored\n", bad, n; exit 1 }
           printf "COST-CHECK PASS: %d counts within +1 %%", n
           if (low) printf " (%d lower by more than 1 %%: record them)", low
           printf "\n" }' "$GOLD" "$W/costs.txt"
