# V.32terbo on the wire: the 16800 and 19200 bit/s signal

What a USR Courier sends at 16800 and 19200 bit/s after E, measured from our
own recordings. This settles gaps G2, G3 and G4 of issue #42
(`vt_technical.md`): the point maps and their labels, the coding, and the
warp. G1 (the rate-signal bits) was settled earlier: B13 names 16800 and B14
names 19200. Section 8 records what the captures leave open (the rate
thresholds), decided from our own simulations.

**Clean room.** The only sources are the published ITU-T V.32 and V.32bis
texts and our recordings. Nothing here comes from D-Modem, SpanDSP,
courier-emu, cryan209/v90modem or BinModem.

## 1. Sources

| Name | Recording (private, `bench-captures/`) | Courier | E (far end) | Far end's state at E's end |
|---|---|---|---|---|
| n0 | `terbo-c3-n0-2026-12-08.cap` | `&N0` | 11.731 s, `0xF999` (14400) | descrambler `0x20DEA2`, 4800 state C |
| n9 | `terbo-c3-n9-2026-12-08.cap` | `&N9` | 13.082 s, `0xF995` (B13 = 1: 16800) | descrambler `0x2FED9A`, 4800 state C |
| n10 | `terbo-c3-n10-2026-12-08.cap` | `&N10` | 11.766 s, `0xF993` (B14 = 1: 19200) | descrambler `0x02E8F3`, 4800 state B |

All three are plan capture C3: the Courier calls our answerer, and we hear the
Courier's signal alone on its channel. n0 is the 14400 call on the same path
(plan capture C4). It is the method check and the scale reference.

"Symbol k" means the k-th symbol after E, so symbol 1 is B1's first.
"Units" are V.32bis signal-space units: the 14400 grid of Figure 2-1 has
points at odd integers, and TRN's points have power 40.

Every number below comes from one command, which prints it:

```sh
build/v32-scan -r R -m 40000 -M map.csv -d bits.txt bench-captures/terbo-c3-nX-2026-12-08.cap
```

with `R` = 4, 5 and 6 for n0, n9 and n10 (`tools/v32_scan.c`, the `-r`
analysis). The tables in Appendices A and B are `map.csv` for n9 and n10.

## 2. Method

1. **Freeze at E.** The receiver's equaliser and carrier frequency trained on
   TRN, whose points are V.32bis's own. They are frozen at E, so every later
   point stays in V.32bis units, whatever the constellation is.
2. **Predict the labels.** With the DTE idle, B1 and the data after it are
   scrambled ones (V.32bis §6). The scrambler state and the differential
   state at E's end give every label exactly: scramble the ones (GPC or GPA
   per role), apply Table 1's differential coding, then Figure 1's encoder.
   With 7 and 8 bits a symbol, that encoder needs only a longer label:
   `Y0 Y1 Y2 Q3 … Qn`, with n = 7 at 16800 and n = 8 at 19200.
3. **Test the coding by repeats.** No point table is assumed. If the
   predicted labels are right, every later sighting of a label lands where
   its first sighting did, within rho (0.4 × the 5th-percentile
   nearest-neighbour distance). A wrong rule scatters them. The run is
   scored for V.32bis's rules (H0) and five variants.
4. **Find the end of the ones.** The ones end where repeats start to fail
   (4 misses in 16 sightings), backed up to the last repeat that held.
5. **Place every label.** Each label's point is the mean of its sightings in
   the ones. The rest are placed by:
   - the quarter-turn rule, read from the labels seen;
   - runs of HDLC flags in the data: a symbol inside a flag run carries known
     bits, so its label follows from the scrambler, Table 1 and Figure 1;
   - the trellis: a symbol near no known point fixes its subset when only one
     Y1Y2 keeps the next 12 decoded symbols on a path.
6. **Decode the data.** The data after the ones is decoded with this map:
   nearest label, trellis state sets, descrambled. It is scored by trellis
   breaks, HDLC flags (against the count random bits would give) and frames
   whose FCS checks.
7. **Fit the geometry.** The points are fitted to a lattice and a radial warp.

**The method holds at 14400 (n0).** All 128 labels land on V.32bis's
14400 table (Figure 2-1), with 0 off. The warp fit is linear: s = 0.99937,
a = +0.000005, rms 0.0079 units. The data from symbol 570 to 40000 decodes
with 0 trellis breaks: 22241 HDLC flags (random bits would give 924.2) and
185 HDLC frames whose FCS checks, 0 that fail.

## 3. G3: the coding is V.32bis's, unchanged

The share of repeat sightings that land where the label was first seen, in
the ones:

| Hypothesis | n0 14400 (1..569) | n9 16800 (1..319) | n10 19200 (1..276) |
|---|---|---|---|
| H0: V.32bis, Table 1 and Figure 1; label `Y0 Y1 Y2 Q3..Qn` | **443/443 (100%)** | **140/140 (100%)** | **62/62 (100%)** |
| H1: the same, uncoded bits reversed (`Qn..Q3`) | 443/443 (100%) | 140/140 (100%) | 62/62 (100%) |
| H2: no differential coding (Y1Y2 = Q1Q2), trellis kept | 45/442 (10.18%) | 14/135 (10.37%) | 7/57 (12.28%) |
| H3: one scrambled bit skipped at E's end | 35/444 (7.88%) | 8/138 (5.80%) | 6/64 (9.38%) |
| H4: one bit fewer a symbol | 6/505 (1.19%) | 2/198 (1.01%) | 0/110 (0%) |
| H5: one bit more a symbol | 3/341 (0.88%) | 0/89 (0%) | 0/31 (0%) |

At the terbo rates, Table 1's differential coding and Figure 1's 8-state
encoder are used unchanged. The bits a symbol are 7 and 8, grouped as
V.32bis groups them: the first bit in time is Q1. The first data symbol
continues the scrambler and the differential state from E's end, as at 14400
(H3 fails).

**H1 ties H0 by construction.** Reversing the uncoded bits only renames
labels within a subset, so the repeats cannot tell the two apart. The bit
order is defined by the map. The tables below use H0's convention, which is
also V.32bis's own at 14400 (n0: 128/128 on Figure 2-1 under H0). A
transmitter that uses H0's labels with these tables sends what the Courier
sends.

**At 19200 the data decodes as well (n10).** Symbols 277 to 1535 decode
with 0 trellis breaks: 576 HDLC flags (random bits would give 39.3).
Before the trellis fill (§4.3), 12 of the 1259 symbols lay near no label.
After it, all 1259 decode. The decoded bits then hold a 152-bit pattern
(flags and short blocks) sent 50 times over: bits 2440 to 10040, 7448 of
7448 bits equal the bit 152 later. Those 152 bits are 19 symbols. The
scrambler's 23-bit state does not repeat at that period, so each repeat
crosses different labels. A wrong label would therefore break different
repeats, and none breaks. No HDLC frame with an FCS falls inside this clean
stretch, so the FCS check ran at 14400 only (§6).

At 16800 (n9), there is no data after the ones. At symbol 329 the far end
changes to a constant tone and retrains. G3 at 16800 rests on the ones
alone, 140/140.

## 4. G2: the 256- and 512-point maps

### 4.1 The rule every terbo map shares

The terbo maps are built like 14400's (n0, n9 and n10 agree):

- **One lattice.** Every point sits on a site s·(i, j) with i + j odd, the
  same family as Figure 2-1 (whose points are (i, j) with i + j odd, s = 1),
  then warped radially (§5). The site spacing s depends on the rate.
- **Subsets are cosets.** The subset Y0Y1Y2 fixes (i mod 4, j mod 4), the
  same way at all three rates (every label of each map, verified):

  | Y0Y1Y2 | 000 | 001 | 010 | 011 | 100 | 101 | 110 | 111 |
  |---|---|---|---|---|---|---|---|---|
  | (i mod 4, j mod 4) | (0, 1) | (0, 3) | (2, 3) | (2, 1) | (1, 2) | (3, 2) | (1, 0) | (3, 0) |

  Within a subset, the least squared distance is 8 times the lattice's
  (16 against 2 site steps squared, all three rates).
- **A quarter turn.** Turning a point +90 degrees about the centre gives
  another point. Q3..Qn are kept, and the subset moves by one fixed
  permutation:

  | Y0Y1Y2 | 000 | 001 | 010 | 011 | 100 | 101 | 110 | 111 |
  |---|---|---|---|---|---|---|---|---|
  | after +90 degrees | 111 | 110 | 100 | 101 | 011 | 010 | 000 | 001 |

  Every pair seen in the ones follows it: n0 124/124, n9 126/126, n10
  84/84. At n10, the labels learned from flags follow it too (16/16), as do
  the labels from the trellis (2/2). It is the same permutation at 14400.
  The permutation is two 4-cycles, so each orbit of 4 sites carries one
  Q3..Qn value and a subset from one cycle.

### 4.2 16800 bit/s: 256 points (n9)

- **Sites:** every site with i + j odd and i² + j² ≤ 157. There are
  exactly 256 such sites. The next radius, 169, is empty.
- **Placement:** 256 of 256 labels are placed, all on distinct sites.
  179 come from the ones (symbols 1 to 319; 237 sightings, 0.0425 units rms
  from their label's mean). The other 77 come by the quarter-turn rule.
- **Spacing:** s = 0.64191 units (r²-only fit; 0.64402 with the r⁴ term).
  The least distance between points is 0.821 units.
- **Not yet checked by data:** no label has been confirmed in decoded data
  at this rate (§3). 76 of the 77 labels placed by the rule were never
  sighted.

### 4.3 19200 bit/s: 512 points (n10)

- **Sites:** every site with i + j odd and i² + j² ≤ 325 (524 sites), less
  three 4-site orbits: (12, 13) at r² = 313, and (6, 17) and (17, 6) at
  r² = 325. The (13, 12) orbit at r² = 313 is used. At r² = 325 the
  (1, 18), (18, 1), (10, 15) and (15, 10) orbits are used. The set is
  symmetric under a quarter turn but not under a mirror, so it is not a pure
  radius cut.
- **Placement:** 512 of 512 labels are placed, all on distinct sites:
  - 214 from the ones (symbols 1 to 276; 110 sightings, 0.0396 units rms);
  - 29 from flag runs in symbols 277 to 1535, with 0 votes that disagree;
  - 265 by the quarter-turn rule;
  - 4 from the trellis: labels 130, 194 and 258 by 6 votes, and label 322
    by a quarter turn of them.
- **The last orbit:** those 4 labels (subsets 010, 011, 100 and 101 with
  Q3..Q8 = 000010) are the orbit of site (2, 9), the only unused inner
  orbit:
  - label 194 at (2, 9)
  - label 322 at (-9, 2)
  - label 130 at (-2, -9)
  - label 258 at (9, -2)
- **Data check:** with them placed, every data symbol from 277 to 1535
  decodes (§3).
- **Spacing:** s = 0.45259 units (r²-only fit; 0.45325 with r⁴). The least
  distance between points is 0.534 units.
- **Labels never seen:** 265 labels are placed by the rule. 243 of them were
  later sighted in the data, where they decoded. The other 22 were never
  sighted. The 4 trellis labels were sighted only as their 6 votes. The
  placement of the 22 rests on the rule, which held on every pair tested.

**Is the 512-point map as clean as the 256-point map?** Yes, on what was
measured:

- 485 labels sighted, against 180 at 16800;
- the rule held on every pair;
- 512 distinct sites, against 256;
- warp residual 0.040 units rms, against 0.052;
- unlike 16800, it is confirmed by decoded data.

It is less certain in one place. The four trellis labels rest on 6 votes,
and nothing has measured them directly.

### 4.4 Scale against 14400

All three maps were measured on the same path, with the receiver frozen at
TRN:

| Rate | Site spacing s (units) | s / s(14400) | Mean power of the map (units²) | Largest radius (units) |
|---|---|---|---|---|
| 14400 (n0) | 0.99933 | 1 | 40.98 | 9.23 |
| 16800 (n9) | 0.64191 | 0.6423 | 40.08 | 9.15 |
| 19200 (n10) | 0.45259 | 0.4529 | 40.02 | 9.34 |

The terbo maps keep TRN's average power (40) and V.32bis's peak radius.
The spacing ratio from 16800 to 19200 is 1.418, close to √2: the 512 map
has twice the points in the same power. How the two ends agree on the scale
was not observed: the scale comes with the rate, and nothing in E changes
it.

## 5. G4: the terbo maps are warped

The points move outward with radius. A uniform lattice fit to the inner half
leaves the outer points 0.54 to 0.57 site steps off (n9, n10), against 0.008
at 14400 (n0). One radial law fits both rates:

```
point = s · Z · (1 + a · r²),   Z = i + j·√-1 (the site),   r = s·|Z|
```

| Rate | s | a (per unit²) | rms off (units) | rms off with + b·r⁴ |
|---|---|---|---|---|
| 14400 (n0) | 0.99933 | +0.000007 | 0.0079 | 0.0079 (b ≈ 0) |
| 16800 (n9, 180 labels) | 0.64191 | +0.002078 | 0.0523 | 0.0521 (a 0.001863, b 2.39e-6) |
| 19200 (n10, 485 labels) | 0.45259 | +0.002099 | 0.0396 | 0.0395 (a 0.002004, b 1.06e-6) |

- **Size of the warp.** It is the same at both rates, a ≈ 0.0021 per unit².
  An edge point (r ≈ 8.1 before the warp) moves out about 14%.
- **The r⁴ term adds nothing.** It improves the fit by under 0.0002 units,
  and its sign and size differ between the rates.
- **No pattern in the residual.** It is flat with radius:
  - n10: 0.029 to 0.044 units across 6 bands;
  - n9: 0.034 to 0.062 units.
- **The warp is the transmitter's.** On the same path, 14400 reaches the
  same radius (9.2 units) and the same power, and stays linear
  (a = 0.000007). The receiver and the line do not bend the terbo points.
- **Fitted rotations.** The fits also return a small rotation: +0.24 degrees
  at n9 and +0.52 degrees at n10, against -0.12 degrees at n0. It is the
  frozen receiver's residual phase, not part of the map. The model points
  in the appendices leave it out. With it left out, the measured points sit
  0.055 units (n9) and 0.069 units (n10) rms from the model, and 0.18 units
  at most.

## 6. Open, and what needs the bench

1. **16800 has no data check.**
   - n9's far end retrained after 319 symbols of ones.
   - 76 of the 256 labels rest on the quarter-turn rule alone.
   - The data coding at 16800 is untested.
   - **Bench: C2 at `&N9`** (`&M0 &K0`, DTE idle, at least 7000 symbols).
     Every label would be seen many times, and a V.42 run would give FCS
     checks.
2. **19200 has no FCS check.**
   - The clean stretch (symbols 277 to 1535) holds no HDLC frame.
   - The four trellis labels rest on 6 votes.
   - **Bench: C2 at `&N10`**, or a longer C3 repeat.
3. **n10 goes bad after symbol 1535** (12.41 s).
   - The point spread grows from 0.07 to 0.17 units.
   - Not verified: it is not our echo, since our side was silent from 11.72
     to 12.72 s. A timing slip against the frozen equaliser is a guess.
   - The analysis stops at 1535. A C2 capture shows whether a Courier
     transmitting at 19200 does this.
4. **The warp law is a fit.**
   - It is not derived: a ≈ 0.0021 per unit² at both rates. A transmitter
     using it matches the measured points to 0.04 to 0.05 units rms.
   - Whether the Courier's receiver needs the warp undone exactly is a C5
     question (a long call, a level step).
   - C5 also covers R4/R5/E at terbo rates and asymmetric speeds.

## 7. How the tables read

There is one row per label:

- **label:** decimal.
- **Y0Y1Y2:** the subset.
- **Q3..Qn:** the uncoded bits, Q3 first. The label's binary form is
  `Y0 Y1 Y2 Q3 … Qn`.
- **site (i, j):** the lattice site.
- **model (x, y):** s·Z·(1 + a r²) with this rate's s and a (§5), in units.
  This is the point to transmit.
- **measured (x, y):** the mean of the sightings, in units. For a label
  never sighted, it is where the label was placed.
- **from:** how the label was placed:
  - `ones`: seen in the ones;
  - `flags`: from flag runs;
  - `turn`: by the quarter-turn rule;
  - `trellis`: from the trellis;
  - `trellis+turn`: a quarter turn of a trellis label.
- **n:** sightings in the data decode. Labels from the ones also count the
  ones.

## 8. Choices the captures leave open, made from our simulations

The captures do not show how a terbo modem picks its rate. libv90modem
decides it the way it does for V.32bis: R3 names the highest common rate
whose threshold the receiver's mean-square error at R3 is under, and a
rate in data is given up when the error passes a second threshold
(`v32_rate_mse`, `v32_retrain_mse` in `v32/v32.c`). The terbo values come
from `v32/test/test_call`'s noise rows: our answerer against the test peer,
mu-law, near and far echo, white noise at both receivers, 8 s of data each
way.

| Rate | Errors in data begin at (mu-law; linear) | Error in data there (4096 per unit²) | R3 threshold | Taken down to (mu-law) | Retrain at |
|---|---|---|---|---|---|
| 19200 | SNR about 27.5 dB (0 at 29, 324 at 27); 26 dB linear | 210 to 250 | 125 | about 30.5 dB | 210 |
| 16800 | SNR about 25 dB (0 at 26, 204 at 24); 23 dB linear | about 430 | 250 | about 27 dB | 430 |

- The error at R3, from TRN's four points, is about 0.8 of the error in
  data at the same SNR, with some 20 % between lines (three noise seeds a
  step, 24 to 34 dB). So a rate is taken 1.3 to 1.4 dB short of where it
  is given up, as 14400 is (1.2 dB), and 2 to 3 dB of SNR short of where
  its errors begin. V.32bis's formula (decisions 2.8 standard deviations
  from a boundary) would give 107 and 214.
- The retrain thresholds sit where errors begin on a linear line. At 19200
  the decision-directed error stops growing past about 350 (a 512-point
  map folds the noise back onto a neighbour), so a threshold at mu-law's
  250 let a call at 26 dB run on with errors: `test_call`'s in-call
  fall-back caught it, and 210 renegotiates it down.
- Raises. Rate renegotiation (V.32bis 8) carries B13 and B14 in R4, R5
  and E like any other rate bit. A terbo answerer does not ask a caller
  whose R2 had neither for a raise to one: a V.32bis caller sends them 0,
  and every such raise would come back held at 14400 by its R5, again at
  each hold-off. A terbo caller that left them out of R2 for its
  receiver's sake still raises by its own policy, since it knows our R1.
- Not decided from a capture, and the live calls should confirm: whether
  the Courier picks its terbo rates as early or as late as this, and
  whether it renegotiates into and out of them as we do (no capture of
  ours has one yet).

Our test peer's double-precision receiver showed what the n10 note above
guesses at (§6.3). With V.32bis's timing-loop gains, the band-edge
detector's pattern noise walked the timing far enough to break the
512-point decisions for some 25 symbols at a time, on a clean line, where
14400 never broke. A quarter of the proportional gain and a tenth of the
integral fixed it. Our own receiver in `v32/` did not show this.

## Appendix A: 16800 bit/s, 256 points (n9)

s = 0.64191, a = 0.002078.

| label | Y0Y1Y2 | Q3..Q7 | site (i, j) | model (x, y) | measured (x, y) | from | n |
|---|---|---|---|---|---|---|---|
| 0 | 000 | 00000 | 0, 1 | 0.0000, 0.6425 | 0.0150, 0.6712 | ones | 3 |
| 1 | 000 | 00001 | 0, 9 | 0.0000, 6.1779 | -0.1074, 6.0859 | ones | 1 |
| 2 | 000 | 00010 | 4, 5 | 2.6578, 3.3222 | 2.6523, 3.3408 | ones | 2 |
| 3 | 000 | 00011 | -4, -11 | -2.8688, -7.8893 | -2.8047, -7.9238 | ones | 1 |
| 4 | 000 | 00100 | 0, 5 | 0.0000, 3.2783 | -0.0146, 3.2939 | ones | 2 |
| 5 | 000 | 00101 | 4, 9 | 2.7809, 6.2570 | 2.7988, 6.2617 | ones | 1 |
| 6 | 000 | 00110 | -4, -7 | -2.7105, -4.7435 | -2.6934, -4.7334 | ones | 2 |
| 7 | 000 | 00111 | -12, 1 | -8.6593, 0.7216 | -8.6982, 0.7041 | turn | 0 |
| 8 | 000 | 01000 | -4, 1 | -2.6050, 0.6513 | -2.6126, 0.6680 | ones | 3 |
| 9 | 000 | 01001 | 8, 5 | 5.5266, 3.4541 | 5.5117, 3.4639 | ones | 2 |
| 10 | 000 | 01010 | -8, 1 | -5.4211, 0.6776 | -5.3145, 0.5996 | ones | 1 |
| 11 | 000 | 01011 | -8, 9 | -5.7728, 6.4945 | -5.6895, 6.5293 | ones | 1 |
| 12 | 000 | 01100 | 4, -3 | 2.6226, -1.9670 | 2.7246, -1.9785 | turn | 0 |
| 13 | 000 | 01101 | 8, -7 | 5.6321, -4.9281 | 5.6595, -4.9277 | ones | 3 |
| 14 | 000 | 01110 | -8, -3 | -5.4563, -2.0461 | -5.4062, -2.0918 | turn | 0 |
| 15 | 000 | 01111 | -12, -3 | -8.7120, -2.1780 | -8.7070, -2.1787 | ones | 2 |
| 16 | 000 | 10000 | 0, -3 | 0.0000, -1.9406 | -0.0596, -1.9199 | ones | 2 |
| 17 | 000 | 10001 | -8, 5 | -5.5266, 3.4541 | -5.5293, 3.5078 | turn | 0 |
| 18 | 000 | 10010 | 0, -7 | 0.0000, -4.6819 | -0.0254, -4.6842 | ones | 3 |
| 19 | 000 | 10011 | 4, -11 | 2.8688, -7.8893 | 2.9414, -7.8750 | turn | 0 |
| 20 | 000 | 10100 | -4, -3 | -2.6226, -1.9670 | -2.5938, -2.0527 | ones | 1 |
| 21 | 000 | 10101 | -8, -7 | -5.6321, -4.9281 | -5.6426, -4.8770 | ones | 1 |
| 22 | 000 | 10110 | 4, -7 | 2.7105, -4.7435 | 2.7310, -4.7231 | ones | 4 |
| 23 | 000 | 10111 | 12, 1 | 8.6593, 0.7216 | 8.6602, 0.7500 | ones | 3 |
| 24 | 000 | 11000 | 4, 1 | 2.6050, 0.6513 | 2.6270, 0.5996 | ones | 2 |
| 25 | 000 | 11001 | -4, 9 | -2.7809, 6.2570 | -2.7598, 6.2012 | ones | 1 |
| 26 | 000 | 11010 | 8, 1 | 5.4211, 0.6776 | 5.4326, 0.7207 | ones | 2 |
| 27 | 000 | 11011 | 8, 9 | 5.7728, 6.4945 | 5.7734, 6.5166 | turn | 0 |
| 28 | 000 | 11100 | -4, 5 | -2.6578, 3.3222 | -2.7285, 3.2578 | ones | 1 |
| 29 | 000 | 11101 | 0, -11 | 0.0000, -7.7926 | -0.0410, -7.7656 | ones | 1 |
| 30 | 000 | 11110 | 8, -3 | 5.4563, -2.0461 | 5.4482, -2.0049 | turn | 0 |
| 31 | 000 | 11111 | 12, -3 | 8.7120, -2.1780 | 8.7188, -2.1865 | ones | 2 |
| 32 | 001 | 00000 | 0, -1 | 0.0000, -0.6425 | -0.0244, -0.6768 | ones | 2 |
| 33 | 001 | 00001 | 0, -9 | 0.0000, -6.1779 | -0.0293, -6.1816 | ones | 1 |
| 34 | 001 | 00010 | -4, -5 | -2.6578, -3.3222 | -2.6445, -3.3516 | ones | 2 |
| 35 | 001 | 00011 | 4, 11 | 2.8688, 7.8893 | 2.8047, 7.9238 | turn | 0 |
| 36 | 001 | 00100 | 0, -5 | 0.0000, -3.2783 | 0.0059, -3.2812 | ones | 2 |
| 37 | 001 | 00101 | -4, -9 | -2.7809, -6.2570 | -2.8262, -6.3359 | ones | 1 |
| 38 | 001 | 00110 | 4, 7 | 2.7105, 4.7435 | 2.6465, 4.6523 | turn | 0 |
| 39 | 001 | 00111 | 12, -1 | 8.6593, -0.7216 | 8.6982, -0.7041 | ones | 2 |
| 40 | 001 | 01000 | 4, -1 | 2.6050, -0.6513 | 2.5859, -0.6953 | ones | 1 |
| 41 | 001 | 01001 | -8, -5 | -5.5266, -3.4541 | -5.5664, -3.4570 | ones | 1 |
| 42 | 001 | 01010 | 8, -1 | 5.4211, -0.6776 | 5.4141, -0.6562 | ones | 2 |
| 43 | 001 | 01011 | 8, -9 | 5.7728, -6.4945 | 5.8057, -6.4727 | ones | 2 |
| 44 | 001 | 01100 | -4, 3 | -2.6226, 1.9670 | -2.7246, 1.9785 | ones | 1 |
| 45 | 001 | 01101 | -8, 7 | -5.6321, 4.9281 | -5.6328, 4.8691 | ones | 1 |
| 46 | 001 | 01110 | 8, 3 | 5.4563, 2.0461 | 5.4434, 2.1055 | ones | 1 |
| 47 | 001 | 01111 | 12, 3 | 8.7120, 2.1780 | 8.6602, 2.2422 | ones | 1 |
| 48 | 001 | 10000 | 0, 3 | 0.0000, 1.9406 | -0.0482, 1.9206 | ones | 3 |
| 49 | 001 | 10001 | 8, -5 | 5.5266, -3.4541 | 5.5293, -3.5078 | ones | 1 |
| 50 | 001 | 10010 | 0, 7 | 0.0000, 4.6819 | -0.1035, 4.6699 | ones | 1 |
| 51 | 001 | 10011 | -4, 11 | -2.8688, 7.8893 | -2.9551, 7.8340 | ones | 1 |
| 52 | 001 | 10100 | 4, 3 | 2.6226, 1.9670 | 2.6040, 1.9800 | ones | 4 |
| 53 | 001 | 10101 | 8, 7 | 5.6321, 4.9281 | 5.6426, 4.8945 | ones | 1 |
| 54 | 001 | 10110 | -4, 7 | -2.7105, 4.7435 | -2.7744, 4.7607 | ones | 2 |
| 55 | 001 | 10111 | -12, -1 | -8.6593, -0.7216 | -8.6699, -0.6816 | ones | 1 |
| 56 | 001 | 11000 | -4, -1 | -2.6050, -0.6513 | -2.5996, -0.5859 | turn | 0 |
| 57 | 001 | 11001 | 4, -9 | 2.7809, -6.2570 | 2.7695, -6.2500 | ones | 1 |
| 58 | 001 | 11010 | -8, -1 | -5.4211, -0.6776 | -5.4268, -0.7334 | turn | 0 |
| 59 | 001 | 11011 | -8, -9 | -5.7728, -6.4945 | -5.7441, -6.5566 | ones | 1 |
| 60 | 001 | 11100 | 4, -5 | 2.6578, -3.3222 | 2.5430, -3.3555 | ones | 1 |
| 61 | 001 | 11101 | 0, 11 | 0.0000, 7.7926 | -0.0410, 7.8066 | turn | 0 |
| 62 | 001 | 11110 | -8, 3 | -5.4563, 2.0461 | -5.4482, 2.0342 | ones | 2 |
| 63 | 001 | 11111 | -12, 3 | -8.7120, 2.1780 | -8.7402, 2.1650 | ones | 2 |
| 64 | 010 | 00000 | -2, -1 | -1.2893, -0.6447 | -1.2819, -0.6387 | turn | 0 |
| 65 | 010 | 00001 | -2, -9 | -1.3773, -6.1977 | -1.3535, -6.2266 | ones | 1 |
| 66 | 010 | 00010 | -6, 3 | -3.9999, 1.9999 | -4.0283, 2.0039 | ones | 2 |
| 67 | 010 | 00011 | -2, 11 | -1.4212, 7.8167 | -1.4297, 7.7858 | ones | 3 |
| 68 | 010 | 00100 | -2, -5 | -1.3157, -3.2892 | -1.2910, -3.3320 | ones | 1 |
| 69 | 010 | 00101 | -10, 3 | -7.0182, 2.1055 | -7.0312, 2.1035 | turn | 0 |
| 70 | 010 | 00110 | -6, -5 | -4.0526, -3.3772 | -4.0176, -3.3952 | ones | 3 |
| 71 | 010 | 00111 | -10, 7 | -7.2380, 5.0666 | -7.2744, 5.0215 | ones | 2 |
| 72 | 010 | 01000 | -2, 3 | -1.2981, 1.9472 | -1.2962, 1.9395 | ones | 3 |
| 73 | 010 | 01001 | -10, -1 | -6.9742, -0.6974 | -6.9629, -0.7100 | ones | 4 |
| 74 | 010 | 01010 | -2, 7 | -1.3421, 4.6973 | -1.3574, 4.7188 | turn | 0 |
| 75 | 010 | 01011 | -10, -5 | -7.1061, -3.5531 | -7.1230, -3.5449 | turn | 0 |
| 76 | 010 | 01100 | -6, -1 | -3.9735, -0.6622 | -3.9297, -0.6758 | ones | 1 |
| 77 | 010 | 01101 | -6, -9 | -4.2373, -6.3559 | -4.1602, -6.3613 | ones | 1 |
| 78 | 010 | 01110 | -6, 7 | -4.1318, 4.8204 | -4.0859, 4.8076 | ones | 2 |
| 79 | 010 | 01111 | -6, 11 | -4.3692, 8.0102 | -4.3802, 8.0150 | ones | 3 |
| 80 | 010 | 10000 | 2, -1 | 1.2893, -0.6447 | 1.2793, -0.6914 | ones | 1 |
| 81 | 010 | 10001 | 2, -9 | 1.3773, -6.1977 | 1.4053, -6.1592 | ones | 2 |
| 82 | 010 | 10010 | 6, 3 | 3.9999, 1.9999 | 4.0039, 2.1328 | ones | 1 |
| 83 | 010 | 10011 | 2, 11 | 1.4212, 7.8167 | 1.4648, 7.7930 | turn | 0 |
| 84 | 010 | 10100 | 2, -5 | 1.3157, -3.2892 | 1.3442, -3.2856 | turn | 0 |
| 85 | 010 | 10101 | 10, 3 | 7.0182, 2.1055 | 7.0322, 2.0908 | ones | 2 |
| 86 | 010 | 10110 | 6, -5 | 4.0526, -3.3772 | 4.0869, -3.4150 | ones | 2 |
| 87 | 010 | 10111 | 10, 7 | 7.2380, 5.0666 | 7.2441, 5.1172 | ones | 1 |
| 88 | 010 | 11000 | 2, 3 | 1.2981, 1.9472 | 1.2930, 1.9316 | ones | 2 |
| 89 | 010 | 11001 | 10, -1 | 6.9742, -0.6974 | 6.9974, -0.6829 | turn | 0 |
| 90 | 010 | 11010 | 2, 7 | 1.3421, 4.6973 | 1.3320, 4.7129 | ones | 1 |
| 91 | 010 | 11011 | 10, -5 | 7.1061, -3.5531 | 7.1211, -3.5046 | turn | 0 |
| 92 | 010 | 11100 | 6, -1 | 3.9735, -0.6622 | 3.9473, -0.6973 | turn | 0 |
| 93 | 010 | 11101 | 6, -9 | 4.2373, -6.3559 | 4.2480, -6.3584 | ones | 2 |
| 94 | 010 | 11110 | 6, 7 | 4.1318, 4.8204 | 4.1445, 4.8125 | turn | 0 |
| 95 | 010 | 11111 | 6, 11 | 4.3692, 8.0102 | 4.4043, 8.0225 | ones | 2 |
| 96 | 011 | 00000 | 2, 1 | 1.2893, 0.6447 | 1.2529, 0.6484 | ones | 2 |
| 97 | 011 | 00001 | 2, 9 | 1.3773, 6.1977 | 1.3818, 6.1504 | ones | 2 |
| 98 | 011 | 00010 | 6, -3 | 3.9999, -1.9999 | 4.0059, -2.0215 | ones | 1 |
| 99 | 011 | 00011 | 2, -11 | 1.4212, -7.8167 | 1.4297, -7.7858 | turn | 0 |
| 100 | 011 | 00100 | 2, 5 | 1.3157, 3.2892 | 1.2822, 3.3008 | ones | 2 |
| 101 | 011 | 00101 | 10, -3 | 7.0182, -2.1055 | 7.0312, -2.1035 | ones | 3 |
| 102 | 011 | 00110 | 6, 5 | 4.0526, 3.3772 | 4.0391, 3.3418 | ones | 2 |
| 103 | 011 | 00111 | 10, -7 | 7.2380, -5.0666 | 7.2383, -5.0005 | ones | 4 |
| 104 | 011 | 01000 | 2, -3 | 1.2981, -1.9472 | 1.3438, -1.9932 | turn | 0 |
| 105 | 011 | 01001 | 10, 1 | 6.9742, 0.6974 | 6.9941, 0.7168 | ones | 1 |
| 106 | 011 | 01010 | 2, -7 | 1.3421, -4.6973 | 1.3223, -4.7344 | ones | 1 |
| 107 | 011 | 01011 | 10, 5 | 7.1061, 3.5531 | 7.1230, 3.5449 | ones | 1 |
| 108 | 011 | 01100 | 6, 1 | 3.9735, 0.6622 | 3.9805, 0.6641 | ones | 1 |
| 109 | 011 | 01101 | 6, 9 | 4.2373, 6.3559 | 4.1602, 6.3613 | turn | 0 |
| 110 | 011 | 01110 | 6, -7 | 4.1318, -4.8204 | 4.0859, -4.8076 | turn | 0 |
| 111 | 011 | 01111 | 6, -11 | 4.3692, -8.0102 | 4.3379, -8.0146 | ones | 2 |
| 112 | 011 | 10000 | -2, 1 | -1.2893, 0.6447 | -1.3135, 0.6270 | ones | 2 |
| 113 | 011 | 10001 | -2, 9 | -1.3773, 6.1977 | -1.4004, 6.1777 | ones | 1 |
| 114 | 011 | 10010 | -6, -3 | -3.9999, -1.9999 | -3.9912, -2.0430 | ones | 2 |
| 115 | 011 | 10011 | -2, -11 | -1.4212, -7.8167 | -1.3955, -7.8203 | ones | 2 |
| 116 | 011 | 10100 | -2, 5 | -1.3157, 3.2892 | -1.3442, 3.2856 | ones | 4 |
| 117 | 011 | 10101 | -10, -3 | -7.0182, -2.1055 | -7.0059, -1.9766 | ones | 1 |
| 118 | 011 | 10110 | -6, 5 | -4.0526, 3.3772 | -4.0957, 3.3730 | ones | 2 |
| 119 | 011 | 10111 | -10, -7 | -7.2380, -5.0666 | -7.2334, -5.0986 | ones | 2 |
| 120 | 011 | 11000 | -2, -3 | -1.2981, -1.9472 | -1.2480, -1.9434 | ones | 2 |
| 121 | 011 | 11001 | -10, 1 | -6.9742, 0.6974 | -6.9974, 0.6829 | ones | 3 |
| 122 | 011 | 11010 | -2, -7 | -1.3421, -4.6973 | -1.3320, -4.6875 | turn | 0 |
| 123 | 011 | 11011 | -10, 5 | -7.1061, 3.5531 | -7.1211, 3.5046 | ones | 3 |
| 124 | 011 | 11100 | -6, 1 | -3.9735, 0.6622 | -4.0117, 0.6338 | ones | 2 |
| 125 | 011 | 11101 | -6, 9 | -4.2373, 6.3559 | -4.2793, 6.3516 | turn | 0 |
| 126 | 011 | 11110 | -6, -7 | -4.1318, -4.8204 | -4.1143, -4.8545 | turn | 0 |
| 127 | 011 | 11111 | -6, -11 | -4.3692, -8.0102 | -4.4014, -8.0020 | ones | 2 |
| 128 | 100 | 00000 | 1, -2 | 0.6447, -1.2893 | 0.6387, -1.2819 | turn | 0 |
| 129 | 100 | 00001 | 9, -2 | 6.1977, -1.3773 | 6.1738, -1.2969 | ones | 1 |
| 130 | 100 | 00010 | -3, -6 | -1.9999, -3.9999 | -2.0371, -3.9648 | ones | 2 |
| 131 | 100 | 00011 | -11, -2 | -7.8167, -1.4212 | -7.7858, -1.4297 | turn | 0 |
| 132 | 100 | 00100 | 5, -2 | 3.2892, -1.3157 | 3.3457, -1.3145 | ones | 1 |
| 133 | 100 | 00101 | -3, -10 | -2.1055, -7.0182 | -2.0811, -7.0391 | ones | 2 |
| 134 | 100 | 00110 | 5, -6 | 3.3772, -4.0526 | 3.3848, -4.0742 | ones | 1 |
| 135 | 100 | 00111 | -7, -10 | -5.0666, -7.2380 | -5.0508, -7.2617 | ones | 2 |
| 136 | 100 | 01000 | -3, -2 | -1.9472, -1.2981 | -1.9932, -1.3438 | ones | 2 |
| 137 | 100 | 01001 | 1, -10 | 0.6974, -6.9742 | 0.7695, -6.9980 | ones | 1 |
| 138 | 100 | 01010 | -7, -2 | -4.6973, -1.3421 | -4.7188, -1.3574 | turn | 0 |
| 139 | 100 | 01011 | 5, -10 | 3.5531, -7.1061 | 3.5449, -7.1230 | turn | 0 |
| 140 | 100 | 01100 | 1, -6 | 0.6622, -3.9735 | 0.6152, -3.9922 | ones | 1 |
| 141 | 100 | 01101 | 9, -6 | 6.3559, -4.2373 | 6.3613, -4.1602 | turn | 0 |
| 142 | 100 | 01110 | -7, -6 | -4.8204, -4.1318 | -4.8076, -4.0859 | turn | 0 |
| 143 | 100 | 01111 | -11, -6 | -8.0102, -4.3692 | -8.0150, -4.3802 | turn | 0 |
| 144 | 100 | 10000 | 1, 2 | 0.6447, 1.2893 | 0.6914, 1.2793 | turn | 0 |
| 145 | 100 | 10001 | 9, 2 | 6.1977, 1.3773 | 6.1943, 1.4170 | ones | 2 |
| 146 | 100 | 10010 | -3, 6 | -1.9999, 3.9999 | -2.1328, 4.0039 | turn | 0 |
| 147 | 100 | 10011 | -11, 2 | -7.8167, 1.4212 | -7.7930, 1.4648 | turn | 0 |
| 148 | 100 | 10100 | 5, 2 | 3.2892, 1.3157 | 3.2832, 1.3223 | ones | 1 |
| 149 | 100 | 10101 | -3, 10 | -2.1055, 7.0182 | -2.1445, 7.0059 | ones | 2 |
| 150 | 100 | 10110 | 5, 6 | 3.3772, 4.0526 | 3.3311, 4.1426 | ones | 2 |
| 151 | 100 | 10111 | -7, 10 | -5.0666, 7.2380 | -5.1172, 7.2754 | ones | 1 |
| 152 | 100 | 11000 | -3, 2 | -1.9472, 1.2981 | -1.9766, 1.2812 | ones | 1 |
| 153 | 100 | 11001 | 1, 10 | 0.6974, 6.9742 | 0.6768, 6.9814 | ones | 2 |
| 154 | 100 | 11010 | -7, 2 | -4.6973, 1.3421 | -4.6875, 1.3320 | ones | 2 |
| 155 | 100 | 11011 | 5, 10 | 3.5531, 7.1061 | 3.5046, 7.1211 | turn | 0 |
| 156 | 100 | 11100 | 1, 6 | 0.6622, 3.9735 | 0.6973, 3.9473 | turn | 0 |
| 157 | 100 | 11101 | 9, 6 | 6.3559, 4.2373 | 6.3516, 4.2793 | ones | 1 |
| 158 | 100 | 11110 | -7, 6 | -4.8204, 4.1318 | -4.8545, 4.1143 | ones | 2 |
| 159 | 100 | 11111 | -11, 6 | -8.0102, 4.3692 | -8.0225, 4.4043 | turn | 0 |
| 160 | 101 | 00000 | -1, 2 | -0.6447, 1.2893 | -0.6387, 1.2819 | ones | 3 |
| 161 | 101 | 00001 | -9, 2 | -6.1977, 1.3773 | -6.1992, 1.3262 | ones | 1 |
| 162 | 101 | 00010 | 3, 6 | 1.9999, 3.9999 | 2.0273, 3.9902 | ones | 1 |
| 163 | 101 | 00011 | 11, 2 | 7.8167, 1.4212 | 7.7858, 1.4297 | turn | 0 |
| 164 | 101 | 00100 | -5, 2 | -3.2892, 1.3157 | -3.3008, 1.2822 | turn | 0 |
| 165 | 101 | 00101 | 3, 10 | 2.1055, 7.0182 | 2.1035, 7.0312 | turn | 0 |
| 166 | 101 | 00110 | -5, 6 | -3.3772, 4.0526 | -3.4648, 4.0742 | ones | 1 |
| 167 | 101 | 00111 | 7, 10 | 5.0666, 7.2380 | 5.0215, 7.2695 | ones | 1 |
| 168 | 101 | 01000 | 3, 2 | 1.9472, 1.2981 | 1.9932, 1.3438 | turn | 0 |
| 169 | 101 | 01001 | -1, 10 | -0.6974, 6.9742 | -0.7402, 6.9336 | ones | 1 |
| 170 | 101 | 01010 | 7, 2 | 4.6973, 1.3421 | 4.7188, 1.3574 | ones | 1 |
| 171 | 101 | 01011 | -5, 10 | -3.5531, 7.1061 | -3.5449, 7.1230 | turn | 0 |
| 172 | 101 | 01100 | -1, 6 | -0.6622, 3.9735 | -0.6641, 3.9805 | turn | 0 |
| 173 | 101 | 01101 | -9, 6 | -6.3559, 4.2373 | -6.3590, 4.2262 | ones | 6 |
| 174 | 101 | 01110 | 7, 6 | 4.8204, 4.1318 | 4.8604, 4.1211 | ones | 2 |
| 175 | 101 | 01111 | 11, 6 | 8.0102, 4.3692 | 8.0146, 4.3379 | turn | 0 |
| 176 | 101 | 10000 | -1, -2 | -0.6447, -1.2893 | -0.6270, -1.3135 | turn | 0 |
| 177 | 101 | 10001 | -9, -2 | -6.1977, -1.3773 | -6.2077, -1.3887 | ones | 3 |
| 178 | 101 | 10010 | 3, -6 | 1.9999, -3.9999 | 2.0312, -3.9974 | ones | 3 |
| 179 | 101 | 10011 | 11, -2 | 7.8167, -1.4212 | 7.7930, -1.4648 | ones | 1 |
| 180 | 101 | 10100 | -5, -2 | -3.2892, -1.3157 | -3.2856, -1.3442 | turn | 0 |
| 181 | 101 | 10101 | 3, -10 | 2.1055, -7.0182 | 1.9766, -7.0059 | turn | 0 |
| 182 | 101 | 10110 | -5, -6 | -3.3772, -4.0526 | -3.3887, -4.0664 | ones | 1 |
| 183 | 101 | 10111 | 7, -10 | 5.0666, -7.2380 | 4.9844, -7.2188 | ones | 1 |
| 184 | 101 | 11000 | 3, -2 | 1.9472, -1.2981 | 1.9492, -1.2402 | ones | 1 |
| 185 | 101 | 11001 | -1, -10 | -0.6974, -6.9742 | -0.6829, -6.9974 | turn | 0 |
| 186 | 101 | 11010 | 7, -2 | 4.6973, -1.3421 | 4.6836, -1.2930 | ones | 3 |
| 187 | 101 | 11011 | -5, -10 | -3.5531, -7.1061 | -3.5046, -7.1211 | turn | 0 |
| 188 | 101 | 11100 | -1, -6 | -0.6622, -3.9735 | -0.6973, -3.9473 | ones | 2 |
| 189 | 101 | 11101 | -9, -6 | -6.3559, -4.2373 | -6.3242, -4.2520 | ones | 1 |
| 190 | 101 | 11110 | 7, -6 | 4.8204, -4.1318 | 4.8125, -4.1445 | ones | 1 |
| 191 | 101 | 11111 | 11, -6 | 8.0102, -4.3692 | 8.0176, -4.3848 | ones | 4 |
| 192 | 110 | 00000 | 1, 0 | 0.6425, 0.0000 | 0.6768, -0.0244 | turn | 0 |
| 193 | 110 | 00001 | 9, 0 | 6.1779, 0.0000 | 6.1816, -0.0293 | turn | 0 |
| 194 | 110 | 00010 | 5, -4 | 3.3222, -2.6578 | 3.2979, -2.6240 | ones | 2 |
| 195 | 110 | 00011 | -11, 4 | -7.8893, 2.8688 | -7.9238, 2.8047 | turn | 0 |
| 196 | 110 | 00100 | 5, 0 | 3.2783, 0.0000 | 3.2812, 0.0059 | turn | 0 |
| 197 | 110 | 00101 | 9, -4 | 6.2570, -2.7809 | 6.2822, -2.7422 | ones | 2 |
| 198 | 110 | 00110 | -7, 4 | -4.7435, 2.7105 | -4.7627, 2.6934 | ones | 2 |
| 199 | 110 | 00111 | 1, 12 | 0.7216, 8.6593 | 0.7041, 8.6982 | turn | 0 |
| 200 | 110 | 01000 | 1, 4 | 0.6513, 2.6050 | 0.6592, 2.6504 | ones | 2 |
| 201 | 110 | 01001 | 5, -8 | 3.4541, -5.5266 | 3.4551, -5.5430 | ones | 1 |
| 202 | 110 | 01010 | 1, 8 | 0.6776, 5.4211 | 0.6562, 5.4141 | turn | 0 |
| 203 | 110 | 01011 | 9, 8 | 6.4945, 5.7728 | 6.4727, 5.8057 | turn | 0 |
| 204 | 110 | 01100 | -3, -4 | -1.9670, -2.6226 | -1.9785, -2.7246 | turn | 0 |
| 205 | 110 | 01101 | -7, -8 | -4.9281, -5.6321 | -4.8984, -5.6615 | ones | 3 |
| 206 | 110 | 01110 | -3, 8 | -2.0461, 5.4563 | -2.0918, 5.4062 | ones | 3 |
| 207 | 110 | 01111 | -3, 12 | -2.1780, 8.7120 | -2.2422, 8.6602 | turn | 0 |
| 208 | 110 | 10000 | -3, 0 | -1.9406, 0.0000 | -1.9206, -0.0482 | turn | 0 |
| 209 | 110 | 10001 | 5, 8 | 3.4541, 5.5266 | 3.5078, 5.5293 | turn | 0 |
| 210 | 110 | 10010 | -7, 0 | -4.6819, 0.0000 | -4.7158, -0.0117 | ones | 2 |
| 211 | 110 | 10011 | -11, -4 | -7.8893, -2.8688 | -7.8750, -2.9414 | ones | 1 |
| 212 | 110 | 10100 | -3, 4 | -1.9670, 2.6226 | -1.9800, 2.6040 | turn | 0 |
| 213 | 110 | 10101 | -7, 8 | -4.9281, 5.6321 | -4.9596, 5.6165 | ones | 3 |
| 214 | 110 | 10110 | -7, -4 | -4.7435, -2.7105 | -4.7607, -2.7744 | turn | 0 |
| 215 | 110 | 10111 | 1, -12 | 0.7216, -8.6593 | 0.7598, -8.6567 | ones | 4 |
| 216 | 110 | 11000 | 1, -4 | 0.6513, -2.6050 | 0.6738, -2.6182 | ones | 2 |
| 217 | 110 | 11001 | 9, 4 | 6.2570, 2.7809 | 6.2500, 2.7695 | turn | 0 |
| 218 | 110 | 11010 | 1, -8 | 0.6776, -5.4211 | 0.7334, -5.4268 | turn | 0 |
| 219 | 110 | 11011 | 9, -8 | 6.4945, -5.7728 | 6.5166, -5.7734 | ones | 2 |
| 220 | 110 | 11100 | 5, 4 | 3.3222, 2.6578 | 3.3359, 2.6836 | ones | 1 |
| 221 | 110 | 11101 | -11, 0 | -7.7926, 0.0000 | -7.8730, -0.0801 | ones | 1 |
| 222 | 110 | 11110 | -3, -8 | -2.0461, -5.4563 | -2.0049, -5.4482 | ones | 2 |
| 223 | 110 | 11111 | -3, -12 | -2.1780, -8.7120 | -2.1074, -8.7246 | ones | 1 |
| 224 | 111 | 00000 | -1, 0 | -0.6425, 0.0000 | -0.6367, -0.0117 | ones | 1 |
| 225 | 111 | 00001 | -9, 0 | -6.1779, 0.0000 | -6.0801, 0.0410 | ones | 1 |
| 226 | 111 | 00010 | -5, 4 | -3.3222, 2.6578 | -3.2891, 2.5859 | ones | 1 |
| 227 | 111 | 00011 | 11, -4 | 7.8893, -2.8688 | 7.9238, -2.8047 | turn | 0 |
| 228 | 111 | 00100 | -5, 0 | -3.2783, 0.0000 | -3.2939, -0.0146 | turn | 0 |
| 229 | 111 | 00101 | -9, 4 | -6.2570, 2.7809 | -6.2715, 2.7852 | ones | 1 |
| 230 | 111 | 00110 | 7, -4 | 4.7435, -2.7105 | 4.6523, -2.6465 | ones | 1 |
| 231 | 111 | 00111 | -1, -12 | -0.7216, -8.6593 | -0.7041, -8.6982 | turn | 0 |
| 232 | 111 | 01000 | -1, -4 | -0.6513, -2.6050 | -0.5762, -2.5625 | ones | 1 |
| 233 | 111 | 01001 | -5, 8 | -3.4541, 5.5266 | -3.5078, 5.4785 | ones | 1 |
| 234 | 111 | 01010 | -1, -8 | -0.6776, -5.4211 | -0.5020, -5.4395 | turn | 1 |
| 235 | 111 | 01011 | -9, -8 | -6.4945, -5.7728 | -6.4370, -5.8257 | ones | 4 |
| 236 | 111 | 01100 | 3, 4 | 1.9670, 2.6226 | 1.9790, 2.6631 | ones | 4 |
| 237 | 111 | 01101 | 7, 8 | 4.9281, 5.6321 | 4.9326, 5.6357 | ones | 2 |
| 238 | 111 | 01110 | 3, -8 | 2.0461, -5.4563 | 2.0566, -5.4531 | ones | 2 |
| 239 | 111 | 01111 | 3, -12 | 2.1780, -8.7120 | 2.2090, -8.7168 | ones | 1 |
| 240 | 111 | 10000 | 3, 0 | 1.9406, 0.0000 | 1.9893, -0.0234 | ones | 2 |
| 241 | 111 | 10001 | -5, -8 | -3.4541, -5.5266 | -3.4512, -5.4922 | ones | 1 |
| 242 | 111 | 10010 | 7, 0 | 4.6819, 0.0000 | 4.5996, -0.0293 | ones | 1 |
| 243 | 111 | 10011 | 11, 4 | 7.8893, 2.8688 | 7.8750, 2.9414 | turn | 0 |
| 244 | 111 | 10100 | 3, -4 | 1.9670, -2.6226 | 2.0527, -2.5938 | turn | 0 |
| 245 | 111 | 10101 | 7, -8 | 4.9281, -5.6321 | 4.9421, -5.6387 | ones | 3 |
| 246 | 111 | 10110 | 7, 4 | 4.7435, 2.7105 | 4.7559, 2.7168 | ones | 1 |
| 247 | 111 | 10111 | -1, 12 | -0.7216, 8.6593 | -0.8105, 8.6172 | ones | 1 |
| 248 | 111 | 11000 | -1, 4 | -0.6513, 2.6050 | -0.5859, 2.5996 | ones | 1 |
| 249 | 111 | 11001 | -9, -4 | -6.2570, -2.7809 | -6.2012, -2.7598 | turn | 0 |
| 250 | 111 | 11010 | -1, 8 | -0.6776, 5.4211 | -0.7334, 5.4268 | ones | 2 |
| 251 | 111 | 11011 | -9, 8 | -6.4945, 5.7728 | -6.5156, 5.7363 | ones | 2 |
| 252 | 111 | 11100 | -5, -4 | -3.3222, -2.6578 | -3.2578, -2.7285 | turn | 0 |
| 253 | 111 | 11101 | 11, 0 | 7.7926, 0.0000 | 7.8066, 0.0410 | ones | 1 |
| 254 | 111 | 11110 | 3, 8 | 2.0461, 5.4563 | 2.0566, 5.4697 | ones | 2 |
| 255 | 111 | 11111 | 3, 12 | 2.1780, 8.7120 | 2.1660, 8.7012 | ones | 1 |

## Appendix B: 19200 bit/s, 512 points (n10)

s = 0.45259, a = 0.002099.

| label | Y0Y1Y2 | Q3..Q8 | site (i, j) | model (x, y) | measured (x, y) | from | n |
|---|---|---|---|---|---|---|---|
| 0 | 000 | 000000 | 0, 1 | 0.0000, 0.4528 | -0.0103, 0.4362 | ones | 3 |
| 1 | 000 | 000001 | 0, 13 | 0.0000, 6.3112 | -0.0723, 6.3121 | turn | 4 |
| 2 | 000 | 000010 | 0, 9 | 0.0000, 4.2152 | -0.0077, 4.1905 | turn | 4 |
| 3 | 000 | 000011 | -16, 1 | -8.0416, 0.5026 | -8.0576, 0.3988 | turn | 2 |
| 4 | 000 | 000100 | 4, 5 | 1.8423, 2.3028 | 1.8384, 2.3089 | turn | 3 |
| 5 | 000 | 000101 | 12, -7 | 5.8818, -3.4310 | 5.9365, -3.3677 | ones | 3 |
| 6 | 000 | 000110 | -4, -11 | -1.9170, -5.2717 | -1.8429, -5.2897 | turn | 4 |
| 7 | 000 | 000111 | 0, 17 | 0.0000, 8.6501 | -0.0048, 8.6384 | turn | 2 |
| 8 | 000 | 001000 | 0, 5 | 0.0000, 2.2873 | -0.0225, 2.2917 | turn | 1 |
| 9 | 000 | 001001 | 4, 13 | 1.9544, 6.3517 | 1.8262, 6.3906 | ones | 1 |
| 10 | 000 | 001010 | 4, 9 | 1.8859, 4.2432 | 1.8546, 4.2754 | turn | 3 |
| 11 | 000 | 001011 | -12, -11 | -6.0499, -5.5457 | -5.9845, -5.6482 | turn | 2 |
| 12 | 000 | 001100 | -4, -7 | -1.8610, -3.2567 | -1.8038, -3.3010 | turn | 4 |
| 13 | 000 | 001101 | -8, 13 | -3.9834, 6.4731 | -4.0268, 6.4426 | ones | 3 |
| 14 | 000 | 001110 | -12, 1 | -5.7697, 0.4808 | -5.7658, 0.4046 | ones | 7 |
| 15 | 000 | 001111 | 4, 17 | 2.0478, 8.7030 | 1.9044, 8.7022 | turn | 2 |
| 16 | 000 | 010000 | -4, 1 | -1.8236, 0.4559 | -1.8608, 0.4171 | turn | 3 |
| 17 | 000 | 010001 | 12, 5 | 5.8257, 2.4274 | 5.8245, 2.4651 | turn | 3 |
| 18 | 000 | 010010 | 8, 5 | 3.7593, 2.3495 | 3.7485, 2.3742 | ones | 4 |
| 19 | 000 | 010011 | -16, -3 | -8.0665, -1.5125 | -8.0879, -1.6055 | turn | 0 |
| 20 | 000 | 010100 | -8, 1 | -3.7219, 0.4652 | -3.7343, 0.4497 | flags | 4 |
| 21 | 000 | 010101 | 12, 9 | 5.9565, 4.4674 | 5.9212, 4.5194 | turn | 4 |
| 22 | 000 | 010110 | -8, 9 | -3.8464, 4.3273 | -3.9036, 4.2727 | turn | 4 |
| 23 | 000 | 010111 | 8, -15 | 4.0706, -7.6324 | 4.1381, -7.5914 | turn | 6 |
| 24 | 000 | 011000 | 4, -3 | 1.8298, -1.3724 | 1.8572, -1.3662 | turn | 6 |
| 25 | 000 | 011001 | 8, -11 | 3.9087, -5.3745 | 3.9686, -5.3493 | turn | 4 |
| 26 | 000 | 011010 | 8, -7 | 3.7966, -3.3221 | 3.8289, -3.3029 | turn | 2 |
| 27 | 000 | 011011 | -16, 5 | -8.1163, 2.5364 | -8.0950, 2.4359 | turn | 1 |
| 28 | 000 | 011100 | -8, -3 | -3.7344, -1.4004 | -3.7090, -1.4102 | turn | 0 |
| 29 | 000 | 011101 | -4, -15 | -1.9979, -7.4923 | -1.9250, -7.5314 | ones | 5 |
| 30 | 000 | 011110 | -12, -3 | -5.7884, -1.4471 | -5.7867, -1.5105 | ones | 3 |
| 31 | 000 | 011111 | 16, -7 | 8.1911, -3.5836 | 8.2213, -3.4733 | turn | 1 |
| 32 | 000 | 100000 | 0, -3 | 0.0000, -1.3630 | 0.0134, -1.3655 | turn | 3 |
| 33 | 000 | 100001 | -12, 5 | -5.8257, 2.4274 | -5.8354, 2.3620 | turn | 7 |
| 34 | 000 | 100010 | -8, 5 | -3.7593, 2.3495 | -3.7809, 2.3020 | ones | 3 |
| 35 | 000 | 100011 | 16, 1 | 8.0416, 0.5026 | 8.0240, 0.5301 | turn | 2 |
| 36 | 000 | 100100 | 0, -7 | 0.0000, -3.2349 | 0.0311, -3.2336 | ones | 6 |
| 37 | 000 | 100101 | -12, 9 | -5.9565, 4.4674 | -5.9640, 4.4110 | turn | 2 |
| 38 | 000 | 100110 | 4, -11 | 1.9170, -5.2717 | 1.9961, -5.2488 | turn | 2 |
| 39 | 000 | 100111 | -8, -15 | -4.0706, -7.6324 | -3.9953, -7.6779 | turn | 3 |
| 40 | 000 | 101000 | -4, -3 | -1.8298, -1.3724 | -1.8142, -1.3796 | turn | 3 |
| 41 | 000 | 101001 | -8, -11 | -3.9087, -5.3745 | -3.8663, -5.3786 | ones | 4 |
| 42 | 000 | 101010 | -8, -7 | -3.7966, -3.3221 | -3.7949, -3.3757 | turn | 2 |
| 43 | 000 | 101011 | 12, -11 | 6.0499, -5.5457 | 6.1135, -5.5117 | turn | 4 |
| 44 | 000 | 101100 | 4, -7 | 1.8610, -3.2567 | 1.8905, -3.2633 | ones | 4 |
| 45 | 000 | 101101 | 8, 13 | 3.9834, 6.4731 | 3.8992, 6.5001 | flags | 6 |
| 46 | 000 | 101110 | 12, 1 | 5.7697, 0.4808 | 5.7653, 0.5443 | turn | 3 |
| 47 | 000 | 101111 | -16, -7 | -8.1911, -3.5836 | -8.1324, -3.6862 | turn | 2 |
| 48 | 000 | 110000 | 4, 1 | 1.8236, 0.4559 | 1.8094, 0.4814 | ones | 4 |
| 49 | 000 | 110001 | -4, 13 | -1.9544, 6.3517 | -2.0411, 6.3508 | ones | 4 |
| 50 | 000 | 110010 | -4, 9 | -1.8859, 4.2432 | -1.9273, 4.1870 | ones | 2 |
| 51 | 000 | 110011 | 16, -3 | 8.0665, -1.5125 | 8.1095, -1.4458 | ones | 3 |
| 52 | 000 | 110100 | 8, 1 | 3.7219, 0.4652 | 3.7354, 0.4693 | turn | 2 |
| 53 | 000 | 110101 | 0, -15 | 0.0000, -7.4456 | 0.0588, -7.4693 | ones | 2 |
| 54 | 000 | 110110 | 8, 9 | 3.8464, 4.3273 | 3.7576, 4.3824 | ones | 2 |
| 55 | 000 | 110111 | -4, 17 | -2.0478, 8.7030 | -2.1784, 8.6374 | ones | 3 |
| 56 | 000 | 111000 | -4, 5 | -1.8423, 2.3028 | -1.9034, 2.3123 | ones | 4 |
| 57 | 000 | 111001 | -12, -7 | -5.8818, -3.4310 | -5.8602, -3.4536 | turn | 3 |
| 58 | 000 | 111010 | 0, -11 | 0.0000, -5.2375 | -0.0269, -5.2413 | flags | 5 |
| 59 | 000 | 111011 | 16, 5 | 8.1163, 2.5364 | 8.0670, 2.6177 | ones | 2 |
| 60 | 000 | 111100 | 8, -3 | 3.7344, -1.4004 | 3.8169, -1.2807 | turn | 2 |
| 61 | 000 | 111101 | 4, -15 | 1.9979, -7.4923 | 2.0727, -7.4463 | turn | 3 |
| 62 | 000 | 111110 | 12, -3 | 5.7884, -1.4471 | 5.8309, -1.3994 | ones | 4 |
| 63 | 000 | 111111 | -12, 13 | -6.1620, 6.6755 | -6.2265, 6.6399 | ones | 4 |
| 64 | 001 | 000000 | 0, -1 | 0.0000, -0.4528 | 0.0203, -0.4675 | turn | 6 |
| 65 | 001 | 000001 | 0, -13 | 0.0000, -6.3112 | 0.0865, -6.2897 | turn | 2 |
| 66 | 001 | 000010 | 0, -9 | 0.0000, -4.2152 | 0.0422, -4.2282 | ones | 3 |
| 67 | 001 | 000011 | 16, -1 | 8.0416, -0.5026 | 8.0538, -0.4236 | turn | 1 |
| 68 | 001 | 000100 | -4, -5 | -1.8423, -2.3028 | -1.8179, -2.3410 | ones | 5 |
| 69 | 001 | 000101 | -12, 7 | -5.8818, 3.4310 | -5.7536, 3.4255 | turn | 1 |
| 70 | 001 | 000110 | 4, 11 | 1.9170, 5.2717 | 1.8586, 5.2833 | ones | 4 |
| 71 | 001 | 000111 | 0, -17 | 0.0000, -8.6501 | 0.0843, -8.6467 | turn | 2 |
| 72 | 001 | 001000 | 0, -5 | 0.0000, -2.2873 | 0.0323, -2.2722 | ones | 3 |
| 73 | 001 | 001001 | -4, -13 | -1.9544, -6.3517 | -1.8643, -6.3367 | ones | 3 |
| 74 | 001 | 001010 | -4, -9 | -1.8859, -4.2432 | -1.8654, -4.2455 | ones | 6 |
| 75 | 001 | 001011 | 12, 11 | 6.0499, 5.5457 | 6.0152, 5.5235 | ones | 4 |
| 76 | 001 | 001100 | 4, 7 | 1.8610, 3.2567 | 1.8199, 3.3271 | turn | 1 |
| 77 | 001 | 001101 | 8, -13 | 3.9834, -6.4731 | 4.0303, -6.4083 | turn | 5 |
| 78 | 001 | 001110 | 12, -1 | 5.7697, -0.4808 | 5.7810, -0.4131 | ones | 5 |
| 79 | 001 | 001111 | -4, -17 | -2.0478, -8.7030 | -1.9748, -8.7270 | ones | 6 |
| 80 | 001 | 010000 | 4, -1 | 1.8236, -0.4559 | 1.8215, -0.3937 | turn | 2 |
| 81 | 001 | 010001 | -12, -5 | -5.8257, -2.4274 | -5.7327, -2.5164 | turn | 3 |
| 82 | 001 | 010010 | -8, -5 | -3.7593, -2.3495 | -3.7801, -2.4287 | turn | 2 |
| 83 | 001 | 010011 | 16, 3 | 8.0665, 1.5125 | 8.0879, 1.6055 | turn | 0 |
| 84 | 001 | 010100 | 8, -1 | 3.7219, -0.4652 | 3.7000, -0.4392 | turn | 3 |
| 85 | 001 | 010101 | -12, -9 | -5.9565, -4.4674 | -5.9309, -4.5426 | ones | 8 |
| 86 | 001 | 010110 | 8, -9 | 3.8464, -4.3273 | 3.8671, -4.2776 | ones | 5 |
| 87 | 001 | 010111 | -8, 15 | -4.0706, 7.6324 | -4.2077, 7.6248 | ones | 2 |
| 88 | 001 | 011000 | -4, 3 | -1.8298, 1.3724 | -1.8044, 1.3834 | ones | 2 |
| 89 | 001 | 011001 | -8, 11 | -3.9087, 5.3745 | -3.8911, 5.3413 | turn | 1 |
| 90 | 001 | 011010 | -8, 7 | -3.7966, 3.3221 | -3.8438, 3.3145 | ones | 1 |
| 91 | 001 | 011011 | 16, -5 | 8.1163, -2.5364 | 8.1349, -2.5079 | turn | 1 |
| 92 | 001 | 011100 | 8, 3 | 3.7344, 1.4004 | 3.7361, 1.4247 | ones | 7 |
| 93 | 001 | 011101 | 4, 15 | 1.9979, 7.4923 | 1.9173, 7.4948 | ones | 8 |
| 94 | 001 | 011110 | 12, 3 | 5.7884, 1.4471 | 5.7595, 1.4876 | ones | 3 |
| 95 | 001 | 011111 | -16, 7 | -8.1911, 3.5836 | -8.2590, 3.4619 | ones | 4 |
| 96 | 001 | 100000 | 0, 3 | 0.0000, 1.3630 | 0.0081, 1.3804 | turn | 1 |
| 97 | 001 | 100001 | 12, -5 | 5.8257, -2.4274 | 5.8238, -2.3915 | ones | 3 |
| 98 | 001 | 100010 | 8, -5 | 3.7593, -2.3495 | 3.7754, -2.3359 | ones | 1 |
| 99 | 001 | 100011 | -16, -1 | -8.0416, -0.5026 | -8.0351, -0.6095 | ones | 4 |
| 100 | 001 | 100100 | 0, 7 | 0.0000, 3.2349 | -0.0472, 3.2297 | ones | 5 |
| 101 | 001 | 100101 | 12, -9 | 5.9565, -4.4674 | 5.9188, -4.4685 | turn | 2 |
| 102 | 001 | 100110 | -4, 11 | -1.9170, 5.2717 | -2.0020, 5.2422 | turn | 0 |
| 103 | 001 | 100111 | 8, 15 | 4.0706, 7.6324 | 3.9795, 7.6966 | ones | 6 |
| 104 | 001 | 101000 | 4, 3 | 1.8298, 1.3724 | 1.8304, 1.4139 | ones | 3 |
| 105 | 001 | 101001 | 8, 11 | 3.9087, 5.3745 | 3.8468, 5.4136 | ones | 6 |
| 106 | 001 | 101010 | 8, 7 | 3.7966, 3.3221 | 3.7539, 3.3296 | ones | 4 |
| 107 | 001 | 101011 | -12, 11 | -6.0499, 5.5457 | -6.0874, 5.5021 | ones | 2 |
| 108 | 001 | 101100 | -4, 7 | -1.8610, 3.2567 | -1.8636, 3.2958 | turn | 1 |
| 109 | 001 | 101101 | -8, -13 | -3.9834, -6.4731 | -3.9798, -6.4994 | flags | 1 |
| 110 | 001 | 101110 | -12, -1 | -5.7697, -0.4808 | -5.7525, -0.4650 | turn | 3 |
| 111 | 001 | 101111 | 16, 7 | 8.1911, 3.5836 | 8.1308, 3.6277 | ones | 3 |
| 112 | 001 | 110000 | -4, -1 | -1.8236, -0.4559 | -1.7977, -0.4562 | turn | 4 |
| 113 | 001 | 110001 | 4, -13 | 1.9544, -6.3517 | 2.0043, -6.3432 | turn | 3 |
| 114 | 001 | 110010 | 4, -9 | 1.8859, -4.2432 | 1.9291, -4.1882 | ones | 3 |
| 115 | 001 | 110011 | -16, 3 | -8.0665, 1.5125 | -8.0913, 1.5243 | turn | 3 |
| 116 | 001 | 110100 | -8, -1 | -3.7219, -0.4652 | -3.7451, -0.5216 | ones | 3 |
| 117 | 001 | 110101 | 0, 15 | 0.0000, 7.4456 | -0.0545, 7.4460 | turn | 5 |
| 118 | 001 | 110110 | -8, -9 | -3.8464, -4.3273 | -3.7614, -4.3433 | ones | 5 |
| 119 | 001 | 110111 | 4, -17 | 2.0478, -8.7030 | 2.1057, -8.7133 | ones | 2 |
| 120 | 001 | 111000 | 4, -5 | 1.8423, -2.3028 | 1.8824, -2.2817 | turn | 2 |
| 121 | 001 | 111001 | 12, 7 | 5.8818, 3.4310 | 5.8826, 3.4627 | turn | 6 |
| 122 | 001 | 111010 | 0, 11 | 0.0000, 5.2375 | -0.0221, 5.2780 | turn | 1 |
| 123 | 001 | 111011 | -16, -5 | -8.1163, -2.5364 | -8.1183, -2.6163 | ones | 4 |
| 124 | 001 | 111100 | -8, 3 | -3.7344, 1.4004 | -3.7854, 1.3485 | turn | 2 |
| 125 | 001 | 111101 | -4, 15 | -1.9979, 7.4923 | -2.0941, 7.4890 | ones | 3 |
| 126 | 001 | 111110 | -12, 3 | -5.7884, 1.4471 | -5.7780, 1.4258 | turn | 2 |
| 127 | 001 | 111111 | 12, -13 | 6.1620, -6.6755 | 6.2232, -6.6002 | turn | 3 |
| 128 | 010 | 000000 | -2, -1 | -0.9071, -0.4536 | -0.9165, -0.4562 | turn | 2 |
| 129 | 010 | 000001 | -2, -13 | -0.9725, -6.3213 | -0.8896, -6.2853 | ones | 3 |
| 130 | 010 | 000010 | -2, -9 | -0.9383, -4.2222 | -0.9038, -4.2309 | trellis | 0 |
| 131 | 010 | 000011 | -14, 7 | -7.0037, 3.5019 | -7.0025, 3.4176 | ones | 3 |
| 132 | 010 | 000100 | -6, 3 | -2.7681, 1.3840 | -2.7544, 1.3710 | turn | 2 |
| 133 | 010 | 000101 | -6, -13 | -2.9549, -6.4023 | -2.8867, -6.4139 | turn | 2 |
| 134 | 010 | 000110 | -2, 11 | -0.9538, 5.2461 | -0.9933, 5.2587 | ones | 4 |
| 135 | 010 | 000111 | -2, -17 | -1.0192, -8.6633 | -0.8792, -8.7166 | turn | 1 |
| 136 | 010 | 001000 | -2, -5 | -0.9165, -2.2912 | -0.8671, -2.2885 | ones | 2 |
| 137 | 010 | 001001 | -14, -1 | -6.8729, -0.4909 | -6.8355, -0.5907 | ones | 3 |
| 138 | 010 | 001010 | -10, 3 | -4.7380, 1.4214 | -4.7410, 1.3834 | turn | 3 |
| 139 | 010 | 001011 | -10, -13 | -5.0494, -6.5642 | -5.0028, -6.6180 | turn | 3 |
| 140 | 010 | 001100 | -6, -5 | -2.7868, -2.3223 | -2.7570, -2.3796 | turn | 2 |
| 141 | 010 | 001101 | -14, -5 | -6.9383, -2.4780 | -6.9469, -2.5832 | turn | 3 |
| 142 | 010 | 001110 | -10, 7 | -4.8158, 3.3711 | -4.8802, 3.3375 | ones | 4 |
| 143 | 010 | 001111 | -10, 15 | -5.1583, 7.7375 | -5.2403, 7.6642 | ones | 2 |
| 144 | 010 | 010000 | -2, 3 | -0.9102, 1.3654 | -0.9374, 1.3369 | turn | 2 |
| 145 | 010 | 010001 | -10, -9 | -4.8781, -4.3903 | -4.8543, -4.4161 | ones | 7 |
| 146 | 010 | 010010 | -10, -1 | -4.7224, -0.4722 | -4.6988, -0.4847 | turn | 3 |
| 147 | 010 | 010011 | -6, 15 | -3.0203, 7.5507 | -3.1135, 7.5306 | turn | 5 |
| 148 | 010 | 010100 | -2, 7 | -0.9258, 3.2403 | -0.9742, 3.2447 | ones | 6 |
| 149 | 010 | 010101 | -10, 11 | -4.9560, 5.4515 | -5.0566, 5.4668 | ones | 1 |
| 150 | 010 | 010110 | -10, -5 | -4.7691, -2.3846 | -4.7462, -2.4794 | turn | 4 |
| 151 | 010 | 010111 | -14, 11 | -7.1999, 5.6570 | -7.2443, 5.6161 | ones | 2 |
| 152 | 010 | 011000 | -6, -1 | -2.7587, -0.4598 | -2.7366, -0.4769 | ones | 3 |
| 153 | 010 | 011001 | -14, 3 | -6.8947, 1.4774 | -6.9132, 1.4228 | turn | 1 |
| 154 | 010 | 011010 | -6, -9 | -2.8521, -4.2782 | -2.7928, -4.3065 | turn | 2 |
| 155 | 010 | 011011 | -14, -9 | -7.0909, -4.5584 | -7.0662, -4.6443 | ones | 4 |
| 156 | 010 | 011100 | -6, 7 | -2.8148, 3.2839 | -2.8352, 3.2760 | flags | 3 |
| 157 | 010 | 011101 | -2, 15 | -0.9943, 7.4573 | -0.9787, 7.4536 | turn | 4 |
| 158 | 010 | 011110 | -6, 11 | -2.8988, 5.3146 | -2.9483, 5.2878 | ones | 9 |
| 159 | 010 | 011111 | -18, -1 | -9.2850, -0.5158 | -9.2933, -0.5717 | turn | 4 |
| 160 | 010 | 100000 | 2, -1 | 0.9071, -0.4536 | 0.9092, -0.4365 | ones | 4 |
| 161 | 010 | 100001 | 2, -13 | 0.9725, -6.3213 | 1.0590, -6.3066 | ones | 2 |
| 162 | 010 | 100010 | 2, -9 | 0.9383, -4.2222 | 0.9756, -4.2100 | turn | 0 |
| 163 | 010 | 100011 | 14, 7 | 7.0037, 3.5019 | 6.9684, 3.5523 | turn | 1 |
| 164 | 010 | 100100 | 6, 3 | 2.7681, 1.3840 | 2.7388, 1.4279 | flags | 4 |
| 165 | 010 | 100101 | 6, -13 | 2.9549, -6.4023 | 3.0331, -6.3706 | ones | 4 |
| 166 | 010 | 100110 | 2, 11 | 0.9538, 5.2461 | 0.9006, 5.2465 | ones | 7 |
| 167 | 010 | 100111 | 2, -17 | 1.0192, -8.6633 | 1.1493, -8.6659 | turn | 3 |
| 168 | 010 | 101000 | 2, -5 | 0.9165, -2.2912 | 0.9556, -2.2929 | flags | 3 |
| 169 | 010 | 101001 | 14, -1 | 6.8729, -0.4909 | 6.8628, -0.4626 | ones | 2 |
| 170 | 010 | 101010 | 10, 3 | 4.7380, 1.4214 | 4.6988, 1.4416 | ones | 5 |
| 171 | 010 | 101011 | 10, -13 | 5.0494, -6.5642 | 5.0732, -6.5129 | ones | 3 |
| 172 | 010 | 101100 | 6, -5 | 2.7868, -2.3223 | 2.7880, -2.3247 | ones | 6 |
| 173 | 010 | 101101 | 14, -5 | 6.9383, -2.4780 | 6.9460, -2.4369 | ones | 6 |
| 174 | 010 | 101110 | 10, 7 | 4.8158, 3.3711 | 4.8156, 3.3091 | turn | 1 |
| 175 | 010 | 101111 | 10, 15 | 5.1583, 7.7375 | 5.0859, 7.7659 | turn | 2 |
| 176 | 010 | 110000 | 2, 3 | 0.9102, 1.3654 | 0.8886, 1.3976 | ones | 2 |
| 177 | 010 | 110001 | 10, -9 | 4.8781, -4.3903 | 4.8771, -4.3288 | ones | 2 |
| 178 | 010 | 110010 | 10, -1 | 4.7224, -0.4722 | 4.7090, -0.4624 | turn | 4 |
| 179 | 010 | 110011 | 6, 15 | 3.0203, 7.5507 | 2.9808, 7.5543 | turn | 4 |
| 180 | 010 | 110100 | 2, 7 | 0.9258, 3.2403 | 0.8919, 3.2674 | turn | 4 |
| 181 | 010 | 110101 | 10, 11 | 4.9560, 5.4515 | 4.9410, 5.4629 | ones | 3 |
| 182 | 010 | 110110 | 10, -5 | 4.7691, -2.3846 | 4.7676, -2.3899 | turn | 1 |
| 183 | 010 | 110111 | 14, 11 | 7.1999, 5.6570 | 7.1414, 5.7156 | flags | 4 |
| 184 | 010 | 111000 | 6, -1 | 2.7587, -0.4598 | 2.7327, -0.4612 | turn | 5 |
| 185 | 010 | 111001 | 14, 3 | 6.8947, 1.4774 | 6.8795, 1.5247 | ones | 3 |
| 186 | 010 | 111010 | 6, -9 | 2.8521, -4.2782 | 2.8856, -4.2835 | turn | 3 |
| 187 | 010 | 111011 | 14, -9 | 7.0909, -4.5584 | 7.1552, -4.4754 | ones | 3 |
| 188 | 010 | 111100 | 6, 7 | 2.8148, 3.2839 | 2.8360, 3.3209 | flags | 2 |
| 189 | 010 | 111101 | 2, 15 | 0.9943, 7.4573 | 0.9170, 7.4277 | ones | 2 |
| 190 | 010 | 111110 | 6, 11 | 2.8988, 5.3146 | 2.8648, 5.3557 | ones | 3 |
| 191 | 010 | 111111 | 18, -1 | 9.2850, -0.5158 | 9.3175, -0.3765 | ones | 4 |
| 192 | 011 | 000000 | 2, 1 | 0.9071, 0.4536 | 0.9134, 0.4400 | turn | 5 |
| 193 | 011 | 000001 | 2, 13 | 0.9725, 6.3213 | 0.8411, 6.3529 | turn | 2 |
| 194 | 011 | 000010 | 2, 9 | 0.9383, 4.2222 | 0.9038, 4.2309 | trellis | 0 |
| 195 | 011 | 000011 | 14, -7 | 7.0037, -3.5019 | 7.0203, -3.4322 | turn | 3 |
| 196 | 011 | 000100 | 6, -3 | 2.7681, -1.3840 | 2.7718, -1.4206 | turn | 2 |
| 197 | 011 | 000101 | 6, 13 | 2.9549, 6.4023 | 2.8974, 6.4356 | ones | 7 |
| 198 | 011 | 000110 | 2, -11 | 0.9538, -5.2461 | 0.9395, -5.2598 | ones | 1 |
| 199 | 011 | 000111 | 2, 17 | 1.0192, 8.6633 | 0.9902, 8.6434 | turn | 1 |
| 200 | 011 | 001000 | 2, 5 | 0.9165, 2.2912 | 0.9215, 2.3075 | turn | 1 |
| 201 | 011 | 001001 | 14, 1 | 6.8729, 0.4909 | 6.8641, 0.5090 | ones | 4 |
| 202 | 011 | 001010 | 10, -3 | 4.7380, -1.4214 | 4.7501, -1.4232 | turn | 5 |
| 203 | 011 | 001011 | 10, 13 | 5.0494, 6.5642 | 4.9784, 6.6232 | turn | 4 |
| 204 | 011 | 001100 | 6, 5 | 2.7868, 2.3223 | 2.7546, 2.3243 | ones | 3 |
| 205 | 011 | 001101 | 14, 5 | 6.9383, 2.4780 | 6.9807, 2.5273 | turn | 3 |
| 206 | 011 | 001110 | 10, -7 | 4.8158, -3.3711 | 4.8397, -3.3364 | turn | 3 |
| 207 | 011 | 001111 | 10, -15 | 5.1583, -7.7375 | 5.2302, -7.6836 | ones | 2 |
| 208 | 011 | 010000 | 2, -3 | 0.9102, -1.3654 | 0.9108, -1.3233 | turn | 5 |
| 209 | 011 | 010001 | 10, 9 | 4.8781, 4.3903 | 4.8319, 4.4660 | ones | 2 |
| 210 | 011 | 010010 | 10, 1 | 4.7224, 0.4722 | 4.7202, 0.5031 | ones | 4 |
| 211 | 011 | 010011 | 6, -15 | 3.0203, -7.5507 | 3.0957, -7.5820 | turn | 0 |
| 212 | 011 | 010100 | 2, -7 | 0.9258, -3.2403 | 0.9871, -3.2600 | turn | 2 |
| 213 | 011 | 010101 | 10, -11 | 4.9560, -5.4515 | 4.9960, -5.4275 | ones | 3 |
| 214 | 011 | 010110 | 10, 5 | 4.7691, 2.3846 | 4.7186, 2.4584 | turn | 3 |
| 215 | 011 | 010111 | 14, -11 | 7.1999, -5.6570 | 7.2514, -5.6130 | turn | 3 |
| 216 | 011 | 011000 | 6, 1 | 2.7587, 0.4598 | 2.7500, 0.4968 | ones | 4 |
| 217 | 011 | 011001 | 14, -3 | 6.8947, -1.4774 | 6.9123, -1.4060 | turn | 2 |
| 218 | 011 | 011010 | 6, 9 | 2.8521, 4.2782 | 2.7947, 4.2959 | turn | 2 |
| 219 | 011 | 011011 | 14, 9 | 7.0909, 4.5584 | 7.0987, 4.6113 | ones | 4 |
| 220 | 011 | 011100 | 6, -7 | 2.8148, -3.2839 | 2.8537, -3.2488 | turn | 5 |
| 221 | 011 | 011101 | 2, -15 | 0.9943, -7.4573 | 1.0849, -7.4357 | turn | 5 |
| 222 | 011 | 011110 | 6, -11 | 2.8988, -5.3146 | 2.9417, -5.3279 | ones | 2 |
| 223 | 011 | 011111 | 18, 1 | 9.2850, 0.5158 | 9.2192, 0.5928 | turn | 3 |
| 224 | 011 | 100000 | -2, 1 | -0.9071, 0.4536 | -0.9353, 0.4627 | turn | 2 |
| 225 | 011 | 100001 | -2, 13 | -0.9725, 6.3213 | -1.0718, 6.3257 | turn | 4 |
| 226 | 011 | 100010 | -2, 9 | -0.9383, 4.2222 | -0.9824, 4.2344 | ones | 1 |
| 227 | 011 | 100011 | -14, -7 | -7.0037, -3.5019 | -7.0235, -3.5385 | flags | 1 |
| 228 | 011 | 100100 | -6, -3 | -2.7681, -1.3840 | -2.7638, -1.3921 | turn | 1 |
| 229 | 011 | 100101 | -6, 13 | -2.9549, 6.4023 | -2.9989, 6.3781 | turn | 2 |
| 230 | 011 | 100110 | -2, -11 | -0.9538, -5.2461 | -0.9027, -5.2504 | ones | 2 |
| 231 | 011 | 100111 | -2, 17 | -1.0192, 8.6633 | -1.0628, 8.6540 | ones | 2 |
| 232 | 011 | 101000 | -2, 5 | -0.9165, 2.2912 | -0.9470, 2.2888 | flags | 5 |
| 233 | 011 | 101001 | -14, 1 | -6.8729, 0.4909 | -6.8587, 0.4441 | turn | 2 |
| 234 | 011 | 101010 | -10, -3 | -4.7380, -1.4214 | -4.7677, -1.4332 | turn | 1 |
| 235 | 011 | 101011 | -10, 13 | -5.0494, 6.5642 | -5.0957, 6.5384 | ones | 7 |
| 236 | 011 | 101100 | -6, 5 | -2.7868, 2.3223 | -2.8303, 2.3139 | turn | 1 |
| 237 | 011 | 101101 | -14, 5 | -6.9383, 2.4780 | -6.9402, 2.3978 | ones | 2 |
| 238 | 011 | 101110 | -10, -7 | -4.8158, -3.3711 | -4.7727, -3.4338 | ones | 5 |
| 239 | 011 | 101111 | -10, -15 | -5.1583, -7.7375 | -5.1026, -7.8192 | turn | 3 |
| 240 | 011 | 110000 | -2, -3 | -0.9102, -1.3654 | -0.9205, -1.3845 | ones | 4 |
| 241 | 011 | 110001 | -10, 9 | -4.8781, 4.3903 | -4.9625, 4.3595 | turn | 1 |
| 242 | 011 | 110010 | -10, 1 | -4.7224, 0.4722 | -4.6959, 0.3375 | turn | 1 |
| 243 | 011 | 110011 | -6, -15 | -3.0203, -7.5507 | -2.9408, -7.5809 | flags | 6 |
| 244 | 011 | 110100 | -2, -7 | -0.9258, -3.2403 | -0.8875, -3.2513 | turn | 3 |
| 245 | 011 | 110101 | -10, -11 | -4.9560, -5.4515 | -4.9014, -5.5104 | turn | 4 |
| 246 | 011 | 110110 | -10, 5 | -4.7691, 2.3846 | -4.7683, 2.3547 | turn | 2 |
| 247 | 011 | 110111 | -14, -11 | -7.1999, -5.6570 | -7.0609, -5.7780 | turn | 1 |
| 248 | 011 | 111000 | -6, 1 | -2.7587, 0.4598 | -2.7607, 0.4166 | ones | 4 |
| 249 | 011 | 111001 | -14, -3 | -6.8947, -1.4774 | -6.9014, -1.5345 | ones | 4 |
| 250 | 011 | 111010 | -6, 9 | -2.8521, 4.2782 | -2.8633, 4.2734 | turn | 4 |
| 251 | 011 | 111011 | -14, 9 | -7.0909, 4.5584 | -7.1539, 4.4602 | turn | 5 |
| 252 | 011 | 111100 | -6, -7 | -2.8148, -3.2839 | -2.7716, -3.3057 | turn | 5 |
| 253 | 011 | 111101 | -2, -15 | -0.9943, -7.4573 | -0.9158, -7.4718 | turn | 4 |
| 254 | 011 | 111110 | -6, -11 | -2.8988, -5.3146 | -2.8789, -5.3815 | turn | 4 |
| 255 | 011 | 111111 | -18, 1 | -9.2850, 0.5158 | -9.3161, 0.4035 | turn | 3 |
| 256 | 100 | 000000 | 1, -2 | 0.4536, -0.9071 | 0.4339, -0.9202 | ones | 3 |
| 257 | 100 | 000001 | 13, -2 | 6.3213, -0.9725 | 6.3232, -0.9439 | ones | 6 |
| 258 | 100 | 000010 | 9, -2 | 4.2222, -0.9383 | 4.2309, -0.9038 | trellis | 0 |
| 259 | 100 | 000011 | -7, -14 | -3.5019, -7.0037 | -3.4830, -7.0271 | turn | 3 |
| 260 | 100 | 000100 | -3, -6 | -1.3840, -2.7681 | -1.3719, -2.7880 | turn | 5 |
| 261 | 100 | 000101 | 13, -6 | 6.4023, -2.9549 | 6.4481, -2.8725 | ones | 2 |
| 262 | 100 | 000110 | -11, -2 | -5.2461, -0.9538 | -5.2459, -0.9914 | turn | 3 |
| 263 | 100 | 000111 | 17, -2 | 8.6633, -1.0192 | 8.6569, -0.9630 | ones | 3 |
| 264 | 100 | 001000 | 5, -2 | 2.2912, -0.9165 | 2.3045, -0.9244 | ones | 5 |
| 265 | 100 | 001001 | 1, -14 | 0.4909, -6.8729 | 0.5303, -6.8105 | turn | 1 |
| 266 | 100 | 001010 | -3, -10 | -1.4214, -4.7380 | -1.3842, -4.7120 | turn | 2 |
| 267 | 100 | 001011 | 13, -10 | 6.5642, -5.0494 | 6.6185, -4.9598 | ones | 8 |
| 268 | 100 | 001100 | 5, -6 | 2.3223, -2.7868 | 2.3643, -2.7715 | ones | 2 |
| 269 | 100 | 001101 | 5, -14 | 2.4780, -6.9383 | 2.5106, -6.8810 | flags | 1 |
| 270 | 100 | 001110 | -7, -10 | -3.3711, -4.8158 | -3.2979, -4.8944 | turn | 2 |
| 271 | 100 | 001111 | -15, -10 | -7.7375, -5.1583 | -7.6814, -5.2612 | ones | 2 |
| 272 | 100 | 010000 | -3, -2 | -1.3654, -0.9102 | -1.3320, -0.9283 | ones | 3 |
| 273 | 100 | 010001 | 9, -10 | 4.3903, -4.8781 | 4.4470, -4.8281 | ones | 4 |
| 274 | 100 | 010010 | 1, -10 | 0.4722, -4.7224 | 0.5164, -4.7148 | turn | 3 |
| 275 | 100 | 010011 | -15, -6 | -7.5507, -3.0203 | -7.5164, -3.0915 | ones | 3 |
| 276 | 100 | 010100 | -7, -2 | -3.2403, -0.9258 | -3.2425, -0.9672 | turn | 4 |
| 277 | 100 | 010101 | -11, -10 | -5.4515, -4.9560 | -5.4668, -5.0566 | turn | 0 |
| 278 | 100 | 010110 | 5, -10 | 2.3846, -4.7691 | 2.4733, -4.7291 | ones | 4 |
| 279 | 100 | 010111 | -11, -14 | -5.6570, -7.1999 | -5.5864, -7.2877 | ones | 4 |
| 280 | 100 | 011000 | 1, -6 | 0.4598, -2.7587 | 0.5045, -2.7215 | turn | 1 |
| 281 | 100 | 011001 | -3, -14 | -1.4774, -6.8947 | -1.4350, -6.9802 | flags | 1 |
| 282 | 100 | 011010 | 9, -6 | 4.2782, -2.8521 | 4.2968, -2.8433 | ones | 4 |
| 283 | 100 | 011011 | 9, -14 | 4.5584, -7.0909 | 4.6747, -7.0250 | turn | 2 |
| 284 | 100 | 011100 | -7, -6 | -3.2839, -2.8148 | -3.2974, -2.8318 | flags | 2 |
| 285 | 100 | 011101 | -15, -2 | -7.4573, -0.9943 | -7.4190, -1.0968 | ones | 2 |
| 286 | 100 | 011110 | -11, -6 | -5.3146, -2.8988 | -5.3000, -2.9397 | turn | 1 |
| 287 | 100 | 011111 | 1, -18 | 0.5158, -9.2850 | 0.5976, -9.3011 | turn | 4 |
| 288 | 100 | 100000 | 1, 2 | 0.4536, 0.9071 | 0.4345, 0.8749 | turn | 1 |
| 289 | 100 | 100001 | 13, 2 | 6.3213, 0.9725 | 6.3117, 1.0694 | turn | 2 |
| 290 | 100 | 100010 | 9, 2 | 4.2222, 0.9383 | 4.2558, 1.0093 | turn | 1 |
| 291 | 100 | 100011 | -7, 14 | -3.5019, 7.0037 | -3.5410, 6.9443 | turn | 1 |
| 292 | 100 | 100100 | -3, 6 | -1.3840, 2.7681 | -1.4287, 2.7478 | flags | 0 |
| 293 | 100 | 100101 | 13, 6 | 6.4023, 2.9549 | 6.3589, 3.0127 | turn | 3 |
| 294 | 100 | 100110 | -11, 2 | -5.2461, 0.9538 | -5.2566, 0.9413 | turn | 2 |
| 295 | 100 | 100111 | 17, 2 | 8.6633, 1.0192 | 8.6438, 1.1276 | turn | 3 |
| 296 | 100 | 101000 | 5, 2 | 2.2912, 0.9165 | 2.2689, 0.9608 | flags | 3 |
| 297 | 100 | 101001 | 1, 14 | 0.4909, 6.8729 | 0.3937, 6.9003 | turn | 2 |
| 298 | 100 | 101010 | -3, 10 | -1.4214, 4.7380 | -1.4626, 4.7141 | ones | 4 |
| 299 | 100 | 101011 | 13, 10 | 6.5642, 5.0494 | 6.4668, 5.1230 | ones | 2 |
| 300 | 100 | 101100 | 5, 6 | 2.3223, 2.7868 | 2.3281, 2.7772 | ones | 3 |
| 301 | 100 | 101101 | 5, 14 | 2.4780, 6.9383 | 2.4067, 6.9425 | turn | 2 |
| 302 | 100 | 101110 | -7, 10 | -3.3711, 4.8158 | -3.4230, 4.7679 | turn | 5 |
| 303 | 100 | 101111 | -15, 10 | -7.7375, 5.1583 | -7.8033, 5.0818 | ones | 5 |
| 304 | 100 | 110000 | -3, 2 | -1.3654, 0.9102 | -1.3557, 0.9350 | turn | 3 |
| 305 | 100 | 110001 | 9, 10 | 4.3903, 4.8781 | 4.3328, 4.9026 | turn | 2 |
| 306 | 100 | 110010 | 1, 10 | 0.4722, 4.7224 | 0.4135, 4.7515 | ones | 5 |
| 307 | 100 | 110011 | -15, 6 | -7.5507, 3.0203 | -7.5591, 2.9515 | turn | 1 |
| 308 | 100 | 110100 | -7, 2 | -3.2403, 0.9258 | -3.2684, 0.8947 | turn | 2 |
| 309 | 100 | 110101 | -11, 10 | -5.4515, 4.9560 | -5.4830, 4.8707 | turn | 1 |
| 310 | 100 | 110110 | 5, 10 | 2.3846, 4.7691 | 2.3793, 4.7693 | ones | 6 |
| 311 | 100 | 110111 | -11, 14 | -5.6570, 7.1999 | -5.6619, 7.1725 | turn | 1 |
| 312 | 100 | 111000 | 1, 6 | 0.4598, 2.7587 | 0.4344, 2.7391 | ones | 6 |
| 313 | 100 | 111001 | -3, 14 | -1.4774, 6.8947 | -1.4733, 6.9823 | turn | 1 |
| 314 | 100 | 111010 | 9, 6 | 4.2782, 2.8521 | 4.2332, 2.9071 | turn | 4 |
| 315 | 100 | 111011 | 9, 14 | 4.5584, 7.0909 | 4.4449, 7.1617 | turn | 2 |
| 316 | 100 | 111100 | -7, 6 | -3.2839, 2.8148 | -3.3418, 2.7748 | flags | 5 |
| 317 | 100 | 111101 | -15, 2 | -7.4573, 0.9943 | -7.4708, 0.9411 | turn | 1 |
| 318 | 100 | 111110 | -11, 6 | -5.3146, 2.8988 | -5.3358, 2.8643 | turn | 1 |
| 319 | 100 | 111111 | 1, 18 | 0.5158, 9.2850 | 0.4353, 9.2790 | turn | 2 |
| 320 | 101 | 000000 | -1, 2 | -0.4536, 0.9071 | -0.4422, 0.9196 | turn | 2 |
| 321 | 101 | 000001 | -13, 2 | -6.3213, 0.9725 | -6.3394, 0.9237 | turn | 2 |
| 322 | 101 | 000010 | -9, 2 | -4.2222, 0.9383 | -4.2309, 0.9038 | trellis+turn | 0 |
| 323 | 101 | 000011 | 7, 14 | 3.5019, 7.0037 | 3.3398, 6.9844 | turn | 0 |
| 324 | 101 | 000100 | 3, 6 | 1.3840, 2.7681 | 1.3773, 2.7703 | ones | 3 |
| 325 | 101 | 000101 | -13, 6 | -6.4023, 2.9549 | -6.4262, 2.8757 | ones | 7 |
| 326 | 101 | 000110 | 11, 2 | 5.2461, 0.9538 | 5.2280, 1.0108 | ones | 5 |
| 327 | 101 | 000111 | -17, 2 | -8.6633, 1.0192 | -8.6746, 0.9191 | turn | 4 |
| 328 | 101 | 001000 | -5, 2 | -2.2912, 0.9165 | -2.2786, 0.9065 | ones | 5 |
| 329 | 101 | 001001 | -1, 14 | -0.4909, 6.8729 | -0.5944, 6.8568 | turn | 2 |
| 330 | 101 | 001010 | 3, 10 | 1.4214, 4.7380 | 1.3602, 4.7537 | ones | 4 |
| 331 | 101 | 001011 | -13, 10 | -6.5642, 5.0494 | -6.6244, 4.9699 | turn | 3 |
| 332 | 101 | 001100 | -5, 6 | -2.3223, 2.7868 | -2.3532, 2.7533 | ones | 3 |
| 333 | 101 | 001101 | -5, 14 | -2.4780, 6.9383 | -2.5166, 6.9316 | turn | 3 |
| 334 | 101 | 001110 | 7, 10 | 3.3711, 4.8158 | 3.3681, 4.8316 | ones | 3 |
| 335 | 101 | 001111 | 15, 10 | 7.7375, 5.1583 | 7.6934, 5.2734 | turn | 0 |
| 336 | 101 | 010000 | 3, 2 | 1.3654, 0.9102 | 1.3578, 0.9243 | ones | 4 |
| 337 | 101 | 010001 | -9, 10 | -4.3903, 4.8781 | -4.4259, 4.8416 | ones | 5 |
| 338 | 101 | 010010 | -1, 10 | -0.4722, 4.7224 | -0.4759, 4.6781 | turn | 4 |
| 339 | 101 | 010011 | 15, 6 | 7.5507, 3.0203 | 7.5068, 3.0886 | ones | 4 |
| 340 | 101 | 010100 | 7, 2 | 3.2403, 0.9258 | 3.2238, 0.9465 | turn | 4 |
| 341 | 101 | 010101 | 11, 10 | 5.4515, 4.9560 | 5.3954, 4.9813 | turn | 2 |
| 342 | 101 | 010110 | -5, 10 | -2.3846, 4.7691 | -2.3717, 4.6911 | turn | 1 |
| 343 | 101 | 010111 | 11, 14 | 5.6570, 7.1999 | 5.5924, 7.2983 | turn | 3 |
| 344 | 101 | 011000 | -1, 6 | -0.4598, 2.7587 | -0.4346, 2.7525 | turn | 2 |
| 345 | 101 | 011001 | 3, 14 | 1.4774, 6.8947 | 1.4280, 6.9148 | flags | 3 |
| 346 | 101 | 011010 | -9, 6 | -4.2782, 2.8521 | -4.3048, 2.8353 | turn | 5 |
| 347 | 101 | 011011 | -9, 14 | -4.5584, 7.0909 | -4.6113, 7.0582 | turn | 3 |
| 348 | 101 | 011100 | 7, 6 | 3.2839, 2.8148 | 3.2232, 2.8660 | turn | 1 |
| 349 | 101 | 011101 | 15, 2 | 7.4573, 0.9943 | 7.4881, 1.1164 | turn | 2 |
| 350 | 101 | 011110 | 11, 6 | 5.3146, 2.8988 | 5.3170, 2.9827 | turn | 2 |
| 351 | 101 | 011111 | -1, 18 | -0.5158, 9.2850 | -0.5215, 9.2637 | ones | 1 |
| 352 | 101 | 100000 | -1, -2 | -0.4536, -0.9071 | -0.4146, -0.9144 | turn | 4 |
| 353 | 101 | 100001 | -13, -2 | -6.3213, -0.9725 | -6.3408, -0.9834 | turn | 4 |
| 354 | 101 | 100010 | -9, -2 | -4.2222, -0.9383 | -4.2059, -0.9842 | ones | 5 |
| 355 | 101 | 100011 | 7, -14 | 3.5019, -7.0037 | 3.5336, -6.9898 | turn | 4 |
| 356 | 101 | 100100 | 3, -6 | 1.3840, -2.7681 | 1.3738, -2.7855 | flags | 2 |
| 357 | 101 | 100101 | -13, -6 | -6.4023, -2.9549 | -6.3442, -3.0178 | ones | 3 |
| 358 | 101 | 100110 | 11, -2 | 5.2461, -0.9538 | 5.2895, -0.9137 | ones | 5 |
| 359 | 101 | 100111 | -17, -2 | -8.6633, -1.0192 | -8.6385, -1.0650 | turn | 1 |
| 360 | 101 | 101000 | -5, -2 | -2.2912, -0.9165 | -2.2794, -0.9427 | flags | 4 |
| 361 | 101 | 101001 | -1, -14 | -0.4909, -6.8729 | -0.4441, -6.8882 | turn | 5 |
| 362 | 101 | 101010 | 3, -10 | 1.4214, -4.7380 | 1.4738, -4.7774 | turn | 2 |
| 363 | 101 | 101011 | -13, -10 | -6.5642, -5.0494 | -6.4938, -5.1307 | ones | 4 |
| 364 | 101 | 101100 | -5, -6 | -2.3223, -2.7868 | -2.3303, -2.7938 | turn | 4 |
| 365 | 101 | 101101 | -5, -14 | -2.4780, -6.9383 | -2.4951, -6.9592 | turn | 3 |
| 366 | 101 | 101110 | 7, -10 | 3.3711, -4.8158 | 3.4082, -4.7745 | ones | 3 |
| 367 | 101 | 101111 | 15, -10 | 7.7375, -5.1583 | 7.8368, -5.0620 | turn | 3 |
| 368 | 101 | 110000 | 3, -2 | 1.3654, -0.9102 | 1.3839, -0.9111 | ones | 6 |
| 369 | 101 | 110001 | -9, -10 | -4.3903, -4.8781 | -4.3445, -4.9170 | ones | 4 |
| 370 | 101 | 110010 | -1, -10 | -0.4722, -4.7224 | -0.4454, -4.7557 | ones | 4 |
| 371 | 101 | 110011 | 15, -6 | 7.5507, -3.0203 | 7.5435, -2.9633 | flags | 3 |
| 372 | 101 | 110100 | 7, -2 | 3.2403, -0.9258 | 3.2032, -0.8843 | ones | 3 |
| 373 | 101 | 110101 | 11, -10 | 5.4515, -4.9560 | 5.5167, -4.9186 | ones | 8 |
| 374 | 101 | 110110 | -5, -10 | -2.3846, -4.7691 | -2.3535, -4.7734 | ones | 1 |
| 375 | 101 | 110111 | 11, -14 | 5.6570, -7.1999 | 5.7247, -7.1519 | turn | 4 |
| 376 | 101 | 111000 | -1, -6 | -0.4598, -2.7587 | -0.4621, -2.7812 | turn | 4 |
| 377 | 101 | 111001 | 3, -14 | 1.4774, -6.8947 | 1.4639, -6.8764 | turn | 1 |
| 378 | 101 | 111010 | -9, -6 | -4.2782, -2.8521 | -4.2662, -2.8711 | ones | 4 |
| 379 | 101 | 111011 | -9, -14 | -4.5584, -7.0909 | -4.4756, -7.1758 | turn | 0 |
| 380 | 101 | 111100 | 7, -6 | 3.2839, -2.8148 | 3.2729, -2.7892 | turn | 0 |
| 381 | 101 | 111101 | 15, -2 | 7.4573, -0.9943 | 7.4408, -0.9238 | turn | 3 |
| 382 | 101 | 111110 | 11, -6 | 5.3146, -2.8988 | 5.3736, -2.8084 | turn | 1 |
| 383 | 101 | 111111 | -1, -18 | -0.5158, -9.2850 | -0.4342, -9.3237 | turn | 4 |
| 384 | 110 | 000000 | 1, 0 | 0.4528, 0.0000 | 0.4542, -0.0076 | ones | 3 |
| 385 | 110 | 000001 | 13, 0 | 6.3112, 0.0000 | 6.3098, 0.0637 | ones | 5 |
| 386 | 110 | 000010 | 9, 0 | 4.2152, 0.0000 | 4.2371, 0.0422 | ones | 3 |
| 387 | 110 | 000011 | 1, 16 | 0.5026, 8.0416 | 0.4132, 8.0490 | ones | 4 |
| 388 | 110 | 000100 | 5, -4 | 2.3028, -1.8423 | 2.3468, -1.7831 | ones | 4 |
| 389 | 110 | 000101 | -7, -12 | -3.4310, -5.8818 | -3.3598, -5.8759 | ones | 4 |
| 390 | 110 | 000110 | -11, 4 | -5.2717, 1.9170 | -5.2590, 1.9146 | turn | 4 |
| 391 | 110 | 000111 | 17, 0 | 8.6501, 0.0000 | 8.6533, 0.0931 | ones | 5 |
| 392 | 110 | 001000 | 5, 0 | 2.2873, 0.0000 | 2.2920, 0.0439 | turn | 0 |
| 393 | 110 | 001001 | 13, -4 | 6.3517, -1.9544 | 6.3822, -1.8408 | ones | 2 |
| 394 | 110 | 001010 | 9, -4 | 4.2432, -1.8859 | 4.2090, -1.8469 | turn | 1 |
| 395 | 110 | 001011 | -11, 12 | -5.5457, 6.0499 | -5.5683, 6.0196 | turn | 4 |
| 396 | 110 | 001100 | -7, 4 | -3.2567, 1.8610 | -3.2917, 1.8537 | ones | 2 |
| 397 | 110 | 001101 | 13, 8 | 6.4731, 3.9834 | 6.3803, 4.0308 | ones | 2 |
| 398 | 110 | 001110 | 1, 12 | 0.4808, 5.7697 | 0.5254, 5.7378 | turn | 1 |
| 399 | 110 | 001111 | 17, -4 | 8.7030, -2.0478 | 8.6985, -2.0011 | ones | 4 |
| 400 | 110 | 010000 | 1, 4 | 0.4559, 1.8236 | 0.4455, 1.7676 | turn | 1 |
| 401 | 110 | 010001 | 5, -12 | 2.4274, -5.8257 | 2.4883, -5.7988 | turn | 0 |
| 402 | 110 | 010010 | 5, -8 | 2.3495, -3.7593 | 2.3649, -3.7629 | turn | 2 |
| 403 | 110 | 010011 | -3, 16 | -1.5125, 8.0665 | -1.5796, 8.0659 | ones | 3 |
| 404 | 110 | 010100 | 1, 8 | 0.4652, 3.7219 | 0.4072, 3.6906 | turn | 4 |
| 405 | 110 | 010101 | 9, -12 | 4.4674, -5.9565 | 4.4968, -5.9261 | ones | 4 |
| 406 | 110 | 010110 | 9, 8 | 4.3273, 3.8464 | 4.2845, 3.9137 | turn | 3 |
| 407 | 110 | 010111 | -15, -8 | -7.6324, -4.0706 | -7.5871, -4.0996 | turn | 1 |
| 408 | 110 | 011000 | -3, -4 | -1.3724, -1.8298 | -1.3307, -1.8404 | ones | 4 |
| 409 | 110 | 011001 | -11, -8 | -5.3745, -3.9087 | -5.3088, -3.9686 | ones | 7 |
| 410 | 110 | 011010 | -7, -8 | -3.3221, -3.7966 | -3.3090, -3.8424 | ones | 4 |
| 411 | 110 | 011011 | 5, 16 | 2.5364, 8.1163 | 2.4381, 8.1472 | turn | 3 |
| 412 | 110 | 011100 | -3, 8 | -1.4004, 3.7344 | -1.4284, 3.7240 | ones | 2 |
| 413 | 110 | 011101 | -15, 4 | -7.4923, 1.9979 | -7.5267, 1.9249 | ones | 3 |
| 414 | 110 | 011110 | -3, 12 | -1.4471, 5.7884 | -1.5423, 5.8008 | turn | 1 |
| 415 | 110 | 011111 | -7, -16 | -3.5836, -8.1911 | -3.4669, -8.2378 | turn | 3 |
| 416 | 110 | 100000 | -3, 0 | -1.3630, 0.0000 | -1.3809, -0.0039 | ones | 3 |
| 417 | 110 | 100001 | 5, 12 | 2.4274, 5.8257 | 2.4441, 5.8018 | ones | 5 |
| 418 | 110 | 100010 | 5, 8 | 2.3495, 3.7593 | 2.3307, 3.7617 | turn | 2 |
| 419 | 110 | 100011 | 1, -16 | 0.5026, -8.0416 | 0.5522, -8.0399 | ones | 3 |
| 420 | 110 | 100100 | -7, 0 | -3.2349, 0.0000 | -3.2534, -0.0185 | turn | 2 |
| 421 | 110 | 100101 | 9, 12 | 4.4674, 5.9565 | 4.3965, 5.9728 | flags | 1 |
| 422 | 110 | 100110 | -11, -4 | -5.2717, -1.9170 | -5.2352, -1.9183 | ones | 2 |
| 423 | 110 | 100111 | -15, 8 | -7.6324, 4.0706 | -7.6274, 4.0366 | turn | 2 |
| 424 | 110 | 101000 | -3, 4 | -1.3724, 1.8298 | -1.3941, 1.8036 | ones | 3 |
| 425 | 110 | 101001 | -11, 8 | -5.3745, 3.9087 | -5.3913, 3.8953 | turn | 2 |
| 426 | 110 | 101010 | -7, 8 | -3.3221, 3.7966 | -3.3445, 3.7376 | turn | 4 |
| 427 | 110 | 101011 | -11, -12 | -5.5457, -6.0499 | -5.5056, -6.1000 | turn | 1 |
| 428 | 110 | 101100 | -7, -4 | -3.2567, -1.8610 | -3.2369, -1.8987 | turn | 2 |
| 429 | 110 | 101101 | 13, -8 | 6.4731, -3.9834 | 6.5002, -3.9262 | flags | 8 |
| 430 | 110 | 101110 | 1, -12 | 0.4808, -5.7697 | 0.5402, -5.7682 | ones | 4 |
| 431 | 110 | 101111 | -7, 16 | -3.5836, 8.1911 | -3.7321, 8.1531 | turn | 2 |
| 432 | 110 | 110000 | 1, -4 | 0.4559, -1.8236 | 0.4744, -1.8531 | turn | 1 |
| 433 | 110 | 110001 | 13, 4 | 6.3517, 1.9544 | 6.3866, 1.9964 | turn | 3 |
| 434 | 110 | 110010 | 9, 4 | 4.2432, 1.8859 | 4.2345, 1.9279 | turn | 2 |
| 435 | 110 | 110011 | -3, -16 | -1.5125, -8.0665 | -1.4760, -8.0708 | ones | 6 |
| 436 | 110 | 110100 | 1, -8 | 0.4652, -3.7219 | 0.5050, -3.7264 | ones | 4 |
| 437 | 110 | 110101 | -15, 0 | -7.4456, 0.0000 | -7.4378, -0.0286 | turn | 2 |
| 438 | 110 | 110110 | 9, -8 | 4.3273, -3.8464 | 4.3955, -3.7891 | turn | 2 |
| 439 | 110 | 110111 | 17, 4 | 8.7030, 2.0478 | 8.7052, 2.0909 | ones | 3 |
| 440 | 110 | 111000 | 5, 4 | 2.3028, 1.8423 | 2.2910, 1.8398 | turn | 0 |
| 441 | 110 | 111001 | -7, 12 | -3.4310, 5.8818 | -3.4756, 5.8251 | ones | 3 |
| 442 | 110 | 111010 | -11, 0 | -5.2375, 0.0000 | -5.2487, -0.0127 | flags | 2 |
| 443 | 110 | 111011 | 5, -16 | 2.5364, -8.1163 | 2.6010, -8.1044 | ones | 5 |
| 444 | 110 | 111100 | -3, -8 | -1.4004, -3.7344 | -1.4104, -3.7233 | ones | 2 |
| 445 | 110 | 111101 | -15, -4 | -7.4923, -1.9979 | -7.4582, -2.0581 | turn | 2 |
| 446 | 110 | 111110 | -3, -12 | -1.4471, -5.7884 | -1.3743, -5.7935 | turn | 3 |
| 447 | 110 | 111111 | 13, 12 | 6.6755, 6.1620 | 6.6086, 6.2646 | ones | 2 |
| 448 | 111 | 000000 | -1, 0 | -0.4528, 0.0000 | -0.4513, 0.0552 | ones | 2 |
| 449 | 111 | 000001 | -13, 0 | -6.3112, 0.0000 | -6.3100, -0.0816 | turn | 1 |
| 450 | 111 | 000010 | -9, 0 | -4.2152, 0.0000 | -4.2360, -0.0381 | ones | 4 |
| 451 | 111 | 000011 | -1, -16 | -0.5026, -8.0416 | -0.4107, -8.0735 | ones | 3 |
| 452 | 111 | 000100 | -5, 4 | -2.3028, 1.8423 | -2.3809, 1.7520 | turn | 0 |
| 453 | 111 | 000101 | 7, 12 | 3.4310, 5.8818 | 3.4013, 5.9452 | turn | 2 |
| 454 | 111 | 000110 | 11, -4 | 5.2717, -1.9170 | 5.2573, -1.8760 | turn | 6 |
| 455 | 111 | 000111 | -17, 0 | -8.6501, 0.0000 | -8.6756, -0.0746 | turn | 2 |
| 456 | 111 | 001000 | -5, 0 | -2.2873, 0.0000 | -2.2619, -0.0377 | ones | 4 |
| 457 | 111 | 001001 | -13, 4 | -6.3517, 1.9544 | -6.3606, 1.8684 | turn | 2 |
| 458 | 111 | 001010 | -9, 4 | -4.2432, 1.8859 | -4.2739, 1.8156 | ones | 2 |
| 459 | 111 | 001011 | 11, -12 | 5.5457, -6.0499 | 5.5767, -5.9769 | turn | 1 |
| 460 | 111 | 001100 | 7, -4 | 3.2567, -1.8610 | 3.2715, -1.8105 | turn | 0 |
| 461 | 111 | 001101 | -13, -8 | -6.4731, -3.9834 | -6.4170, -4.0459 | turn | 0 |
| 462 | 111 | 001110 | -1, -12 | -0.4808, -5.7697 | -0.4258, -5.8115 | turn | 0 |
| 463 | 111 | 001111 | -17, 4 | -8.7030, 2.0478 | -8.7703, 1.9819 | turn | 3 |
| 464 | 111 | 010000 | -1, -4 | -0.4559, -1.8236 | -0.4288, -1.8319 | ones | 2 |
| 465 | 111 | 010001 | -5, 12 | -2.4274, 5.8257 | -2.4579, 5.7809 | ones | 3 |
| 466 | 111 | 010010 | -5, 8 | -2.3495, 3.7593 | -2.3811, 3.7591 | ones | 6 |
| 467 | 111 | 010011 | 3, -16 | 1.5125, -8.0665 | 1.6084, -8.0479 | turn | 6 |
| 468 | 111 | 010100 | -1, -8 | -0.4652, -3.7219 | -0.5326, -3.7316 | flags | 1 |
| 469 | 111 | 010101 | -9, 12 | -4.4674, 5.9565 | -4.5433, 5.9234 | turn | 1 |
| 470 | 111 | 010110 | -9, -8 | -4.3273, -3.8464 | -4.2896, -3.8938 | ones | 5 |
| 471 | 111 | 010111 | 15, 8 | 7.6324, 4.0706 | 7.5784, 4.0985 | turn | 3 |
| 472 | 111 | 011000 | 3, 4 | 1.3724, 1.8298 | 1.3759, 1.8345 | ones | 3 |
| 473 | 111 | 011001 | 11, 8 | 5.3745, 3.9087 | 5.4135, 3.9149 | ones | 2 |
| 474 | 111 | 011010 | 7, 8 | 3.3221, 3.7966 | 3.2689, 3.8843 | turn | 2 |
| 475 | 111 | 011011 | -5, -16 | -2.5364, -8.1163 | -2.4637, -8.1229 | ones | 2 |
| 476 | 111 | 011100 | 3, -8 | 1.4004, -3.7344 | 1.4298, -3.7154 | ones | 4 |
| 477 | 111 | 011101 | 15, -4 | 7.4923, -1.9979 | 7.4809, -1.9370 | turn | 1 |
| 478 | 111 | 011110 | 3, -12 | 1.4471, -5.7884 | 1.5410, -5.7324 | turn | 0 |
| 479 | 111 | 011111 | 7, 16 | 3.5836, 8.1911 | 3.5226, 8.2356 | turn | 2 |
| 480 | 111 | 100000 | 3, 0 | 1.3630, 0.0000 | 1.3782, 0.0600 | turn | 1 |
| 481 | 111 | 100001 | -5, -12 | -2.4274, -5.8257 | -2.4204, -5.8757 | turn | 3 |
| 482 | 111 | 100010 | -5, -8 | -2.3495, -3.7593 | -2.2969, -3.7754 | turn | 0 |
| 483 | 111 | 100011 | -1, 16 | -0.5026, 8.0416 | -0.5434, 8.0341 | ones | 4 |
| 484 | 111 | 100100 | 7, 0 | 3.2349, 0.0000 | 3.2278, 0.0380 | ones | 3 |
| 485 | 111 | 100101 | -9, -12 | -4.4674, -5.9565 | -4.4236, -6.0021 | flags | 1 |
| 486 | 111 | 100110 | 11, 4 | 5.2717, 1.9170 | 5.2691, 1.9949 | ones | 4 |
| 487 | 111 | 100111 | 15, -8 | 7.6324, -4.0706 | 7.6490, -4.0000 | ones | 2 |
| 488 | 111 | 101000 | 3, -4 | 1.3724, -1.8298 | 1.3281, -1.8555 | ones | 1 |
| 489 | 111 | 101001 | 11, -8 | 5.3745, -3.9087 | 5.4390, -3.8887 | ones | 3 |
| 490 | 111 | 101010 | 7, -8 | 3.3221, -3.7966 | 3.3215, -3.7123 | ones | 2 |
| 491 | 111 | 101011 | 11, 12 | 5.5457, 6.0499 | 5.5159, 6.1323 | ones | 2 |
| 492 | 111 | 101100 | 7, 4 | 3.2567, 1.8610 | 3.2079, 1.8838 | turn | 3 |
| 493 | 111 | 101101 | -13, 8 | -6.4731, 3.9834 | -6.5203, 3.9166 | flags | 4 |
| 494 | 111 | 101110 | -1, 12 | -0.4808, 5.7697 | -0.5330, 5.7062 | ones | 3 |
| 495 | 111 | 101111 | 7, -16 | 3.5836, -8.1911 | 3.6401, -8.1238 | ones | 4 |
| 496 | 111 | 110000 | -1, 4 | -0.4559, 1.8236 | -0.4673, 1.8458 | turn | 5 |
| 497 | 111 | 110001 | -13, -4 | -6.3517, -1.9544 | -6.2952, -1.9812 | turn | 1 |
| 498 | 111 | 110010 | -9, -4 | -4.2432, -1.8859 | -4.1797, -1.9141 | turn | 0 |
| 499 | 111 | 110011 | 3, 16 | 1.5125, 8.0665 | 1.4321, 8.0780 | ones | 3 |
| 500 | 111 | 110100 | -1, 8 | -0.4652, 3.7219 | -0.4719, 3.6684 | ones | 2 |
| 501 | 111 | 110101 | 15, 0 | 7.4456, 0.0000 | 7.4328, 0.0673 | ones | 2 |
| 502 | 111 | 110110 | -9, 8 | -4.3273, 3.8464 | -4.3788, 3.7911 | turn | 2 |
| 503 | 111 | 110111 | -17, -4 | -8.7030, -2.0478 | -8.7021, -2.1851 | ones | 2 |
| 504 | 111 | 111000 | -5, -4 | -2.3028, -1.8423 | -2.2878, -1.8291 | turn | 3 |
| 505 | 111 | 111001 | 7, -12 | 3.4310, -5.8818 | 3.4414, -5.8691 | turn | 0 |
| 506 | 111 | 111010 | 11, 0 | 5.2375, 0.0000 | 5.2317, 0.0554 | flags | 3 |
| 507 | 111 | 111011 | -5, 16 | -2.5364, 8.1163 | -2.6229, 8.0948 | ones | 5 |
| 508 | 111 | 111100 | 3, 8 | 1.4004, 3.7344 | 1.3955, 3.6529 | turn | 1 |
| 509 | 111 | 111101 | 15, 4 | 7.4923, 1.9979 | 7.4468, 2.0236 | ones | 2 |
| 510 | 111 | 111110 | 3, 12 | 1.4471, 5.7884 | 1.4336, 5.8184 | ones | 1 |
| 511 | 111 | 111111 | -13, -12 | -6.6755, -6.1620 | -6.6475, -6.2041 | turn | 2 |
