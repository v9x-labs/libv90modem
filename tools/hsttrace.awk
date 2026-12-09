# BENCH-ONLY (hst-call-trace, never merged): decodes the HST pump trace
# (modem/hst_pump.h trace_look) out of a call's decision records.
#
# Input: one decision record a line, "MS RX_BPS_TO" (the record's ms and
# its rx_bps_to), the hst_ask records of action none only, in the order
# read. Output: one line a state change, at its own time (since the pump
# began, 20 ms; the 40.96 s wrap undone while the changes come in order)
# and the record's ms (which may be up to a second or two later: the
# words wait for their turn). A triple broken by a word lost is flagged.
function rc(n) { return n == 0 ? "none" : n == 1 ? "wait" : n == 2 ? "ones" : n == 3 ? "marks" : n == 4 ? "train" : n == 5 ? "ask" : n == 6 ? "follow" : "?" n }
function rev(n) { return n == 0 ? "none" : n == 1 ? "grant" : n == 2 ? "listen" : n == 3 ? "gap" : n == 4 ? "train" : "?" n }
function st(n) { return n == 0 ? "idle" : n == 1 ? "ab" : n == 2 ? "train" : n == 3 ? "data" : n == 4 ? "nocarrier" : n == 5 ? "unlocked" : n == 6 ? "trainfail" : "?" n }
function bits(w, lo, n) { return int(w / 2 ^ lo) % 2 ^ n }
BEGIN { wrap = 0; prev = -1 }
{
    w = int($2 / 100); ty = bits(w, 0, 2); id = bits(w, 2, 2)
    if (ty == 1) { if (have) print "(word lost before " $1 " ms)"; a = w; aid = id; ams = $1; have = 1; next }
    if (ty == 2) { if (have == 1 && id == aid) { b = w; have = 2 } else { print "(word lost before " $1 " ms)"; have = 0 } next }
    if (ty == 3) {
        if (have != 2 || id != aid) { print "(word lost before " $1 " ms)"; have = 0; next }
        have = 0
        t = bits(w, 5, 11)
        if (prev >= 0 && t < prev) wrap += 2048
        prev = t
        printf "t %7.2f s (rec %s ms): frx code %d armed %d %s | code %d rc %s order 0x%d%d | %s rev %s%s\n",
            (t + wrap) * 0.02, ams, bits(a, 4, 3), bits(a, 7, 3), st(bits(b, 13, 3)), bits(a, 10, 3), rc(bits(a, 13, 3)),
            bits(b, 4, 2), bits(b, 6, 3), bits(b, 9, 1) ? "back" : "fwd", rev(bits(b, 10, 3)), bits(w, 4, 1) ? " take-watch" : ""
        next
    }
    print "(not a trace word: " $0 ")"
}
