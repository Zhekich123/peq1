# pteq — model of a passive tube equalizer

A description of the circuit and the model in our own words: topology, component values, mechanisms. Information
about the reference the model is compared against (which plug-in it is, its parameters and measurements), the fitting
log and the reports live in the private part of the project.

## Circuit and model (iteration 1: the linear passive network)

### Topology
Based on published schematics of the unit and their analysis in open sources (the list is in the private part,
`schematics/SOURCES.md`). No third-party code is used, only the schematic. Schematic values are starting points; the
final values are fitted to measurements of the reference.

```
Vin --Rs-- in --Rhb1--+--Rhb2--+ n2            Rhb — HF boost pot as a divider
                      +--C--L--Rq--+            the LC tank bypasses the lower part; Rq — "HF Q"
n2 --[a: Rch1 + (Rch2 || (R75 + C_hf))]-- n5   Rch — HF atten pot as a divider
n2 --[b: (Rcl || C_lc) + R1k + R10k]----- n5   LF atten; output taken between R1k and R10k
n5 -- (Rbl || C_lb) -- ground                   LF boost
```
The main lesson from the measurements: my first circuit (a simple ladder of "series arm + shunt arm") could not
reproduce the Boost + Atten combination (in the reference the LF cut almost disappears at 20 Hz with full boost and
deepens the dip around 1 kHz). In the correct circuit this follows from the two parallel branches between n2 and n5.

### Output stage (linear part)
- All knobs at zero: +1.14 dB; 1st-order HPF around 1 Hz, 1st-order LPF around 90 kHz (from phase and the −0.3 dB
  roll-off at 20 kHz).
- Enable = Out: the network is bypassed with a 1st-order shelf (+0.7 dB towards 8 kHz), fitted separately.
- Power Off is a clean bypass; Output is a clean gain.

### Digital implementation (core_dsp)
- WDF with chowdsp_wdf, series and parallel adaptors only (no R-type needed).
- Internal rate ≥ 352.8 kHz (8× at 44.1/48, 4× at 88.2/96, 2× at 176.4/192), linear-phase FIR filters, latency is an
  integer number of samples.
- Pre-warping for the bilinear transform: the LC tank matches the analog reactance at two points (f0 and f0/2), the
  HF atten capacitor at min(selected, 12 kHz), the output LPF at 10 kHz.
- Difference between WDF and the analog model (Catch2 test): ≤ 0.04 dB in 30 Hz – 15 kHz, ≤ 0.075 dB at the edges.
- Pot tapers are monotonic tables on 11 nodes with Fritsch–Carlson interpolation, fitted to measurements
  (group `taper`: each knob at 1–9).

## Amplifier circuit: factory schematic (values)
Source: the manufacturer's service documentation (private part, `schematics/`; p. 7; not published). Read on 26.11
(log, iteration 19); the operating point of the circuit model was checked against it.
- Input: input transformer (600 Ω, 620 Ω load) → passive EQ → interstage transformer (centre-tapped secondary, 43k
  (or 47k) and 270 pF across the secondary) → grids of BOTH 12AX7 triodes in antiphase: a differential input stage.
- 12AX7 (ECC83): common cathode 820 Ω (+1.3 V); plates +140 V, 200k 1 W loads to +250 V; 20 pF between plates.
- **Negative feedback through the output transformer is present:** a separate (tertiary) winding of the output
  transformer (pins 3–5, 1000 Ω and 1.1k; in the model 1 kΩ from its centre to ground) feeds the 12AX7 cathodes through
  2 × 360 Ω. The loop covers both stages and the output transformer.
- Coupling to the 12AU7: 0.25 µF, 1M grid leaks to a +31 V node (470k / 62k divider from +250 V, 40 µF); τ = 0.25 s.
- 12AU7 (ECC82): push-pull output, cathodes at +40 V, 4700 Ω in each half ("matched") ‖ 50 µF/50 V (τ = 0.235 s —
  matches the slow rise of the ceiling, iteration 12); plates to the output transformer (primary 1-2-4…6, centre tap
  +290 V, 40 µF).
- Output: output transformer secondary (strapped for 600/300/150/75 Ω loads), 0.003 µF + 620 Ω at the output.
- Power supply: 6X4, +355/+345/+325 V; 470 Ω 2 W, 1000 Ω 1 W, 2200 Ω 1 W, 47k, 360 Ω, 40 µF/450 V; 6.3 V heaters
  elevated to +60 V (270k / 62k, 0.3 µF). Datasheet: +21 dBm maximum, 0.15 % distortion at +10 dBm.
- Operating point of the circuit model (iteration 19, `peq1_ppamp`): 12AX7 cathode +1.17 V (+1.3 per schematic), plate
  +150 V (+140), 12AU7 cathodes +40.3 V (+40), grids +31 V. The ~1 Hz small-signal HPF of the linear model comes from the
  coupling and cathode networks.
- Iteration 19: a circuit model with these values (strong feedback, cathode bias, grid current, magnetisation inside
  the loop) did not reproduce the clipping shape and was rejected; the plug-in uses the empirical model below.

## Nonlinear part (iterations 3–10, model v7 + dynamic limiter)
Placed after the passive network and before the output HPF/LPF (`Network::nonlinear()`, at the internal rate
≥ 352.8 kHz).

1. **Tube** — memoryless function of the input x (soft limit ±12), u = x/ZS, ZS = 4: polynomial t2..t5, x|x| (tx),
   a saturating cube t3s·u³/(1 + (u/us)²) (H3 grows more slowly at high levels), |x| through a 5 Hz HPF (tabs) and
   |x| through a 2 kHz HPF (tabs_hp — the phase of quiet H2). Even terms go through a 5 Hz HPF.
   **Model version 2 (iteration 69):** the even part of the tube is t2·u² + t4·u⁴ + Σ te_j·s_j·ln ch(u/s_j),
   s = 0.5, 1, 2, 4. The saturating even terms grow as u² at small signal and as |u| at large signal; together with t4
   they give the H4 dip around +12 dBFS at the tube input and a constant H2 phase at high levels. In version 1 a plain
   t4·u⁴ produced excess H4 (+7…+12 dB) and rotated the H2 phase by 20–50°. Fitted on the 1 kHz steps only (the flux is
   small there and the harmonics come from the tube); the held-out 1 kHz sets improved as much as the training ones.
   Version 1 stays in the code (`modelVersion`).
   Known: at 5 kHz after an HF boost the reference's H4 dip falls at a different level (−12 dBFS); fitting at 1 kHz only
   does not catch it (H4 −107 vs −111 dBc at −6 dBFS).
   **Model version 3 (iteration 73):** the multiplier of the even part of the magnetisation curve (1 + ge·e) takes a slow
   envelope e of the signal amplitude ((x/10)², 100 ms) instead of the flux: the even component the reference adds on
   loud lows is the same at 50 and 100 Hz, while the flux differs fourfold there. Harmonics: +18 points within
   tolerance, drums 0.3 dB better.
   **Model version 4 (iteration 80):** the even part of the flux curve is the even part of a biased saturation
   eb·s/2·[tanh((z + b)/s) + tanh((b − z)/s) − 2·tanh(b/s)] (DC bias of the core), 3 parameters instead of the pair
   kq·z²/(1 + (z/zq)²) and a set of 8 even ln ch terms: the old terms were individually 10–20 dB stronger than the
   result and almost cancelled each other (compensating errors, diagnostics 46/71/77). Fitted on steps and material
   together; harmonics within tolerance +2, no degradation on material.
   **Model version 5 (iteration 85):** a harder limiter knee in the tube (shape exponent of g(r) = r/(1+|r|^p)^(1/p)
   44 → 61.6): on hits above the clipping ceiling the residual in the 150–400 Hz band is lower; harmonic steps do not
   reach clipping and are unchanged. The attack/release of the clipping envelope do not matter on short hits; the
   ceilings are optimal (±0.5 % is 1–1.6 dB worse).
   **Version 6 (iteration 95) — a candidate, not given to new instances:** clipping-window dynamics with cathode charge
   through a 2nd-order LPF; better on synthetic bursts, worse on real hits. Its dynamics only apply to version 6.
   **Model version 7 (iteration 109, based on 5):** a bounded sixth-power term k6·z⁶/(1 + (z/z6)⁶) is added to the
   magnetisation curve (k6 = −4.55·10⁹, z6 = 0.0176). Fine 50 Hz steps (−15…+3 dBFS in 1 dB steps): below clipping the
   reference has no H6 (noise floor, random phase), while the model's biased saturation of the main curve produced a
   steady H6 at −90° phase (up to −110 dBc at −4 dBFS). The bias cannot be removed because H2/H3/H4 come from it too
   (checked); an unbounded z⁶ blows up on LF material where the flux is larger than on the steps, so the term is
   bounded (at large flux it is constant and does not pass the transformer's differentiator). H6 at −4/−3 dBFS
   −110 → −115 dBc; harmonics within tolerance +11 points, material unchanged. The term is part of the curve table, so
   the CPU load does not change.
   **Model version 8 (iteration 110, based on 7):** the even part of the tube is a piecewise-linear curve (linear
   interpolation with step h = 0.05 in tube input, a node at zero). Quiet 1 and 5 kHz steps (−60…−24 dBFS): the
   reference's H2 is constant in dBc (−107.3 dBc, phase −136°) at all levels up to −30 dBFS and at both frequencies,
   above that it rises at the usual 1 dB/dB. This is how an even function given by a linearly interpolated table
   behaves: while the amplitude is smaller than the step, the kink at zero has different slopes (|x|) and H2 does not
   depend on level; at amplitudes much larger than the step the piecewise curve matches the smooth one. Two quantities
   (strength of the quadratic part and the step) describe all 13 levels with 0.15 dB RMS. The earlier attempt —
   separate |x| terms — did not work: such a term stays at high levels too (spoiling −30…−24 dBFS); version 8 has none.
   Implementation: piecewise minus smooth curve = c2·h²·fr(1 − fr), fr is the fractional part of x/h,
   c2 = f''(0)/2 (exact for the quadratic part) — one floor and two multiplications per sample. Quiet H2 at 1/5 kHz is
   within tolerance (−36 dBFS: 5 dB → 0.7 dB), report rows outside tolerance 31 → 23, material unchanged. The phase
   remains: −136° in the reference, −175…−179° in the model; at 100 Hz, where the floor adds to the quadratic part,
   this gives 1.3 dB at −36 dBFS. An |x| term through an HPF does not remove this difference (checked).
2. **Tube limiter** (iterations 6, 8) — right after the polynomial, before the transformer: L·r/(1 + |r|^p)^(1/p),
   asymmetric (Lp = 12.24, Ln = 13.77, p = 80). The transformer flux is computed from the already clipped signal — this
   gives the clipping "shelves" on loud drums their tilt and offset, as in the reference.
   **Iteration 8:** with a long loud signal the gain of the already clipped signal slowly rises:
   output = m(t)·clip(y), m = 1 + kw·max(e − e0, 0), e is the envelope of |clip(y)|/Lp (174 ms attack, 247 ms
   release; kw = 1.443, e0 = 0.727). The clipping shape stays the same as the static one (H3/H5/H7 in deep clipping
   match), while the ceiling rises from ~14 to 17–22 within 150–250 ms after a level step (as in the reference).
   Sparse drum hits do not build up the envelope, so for them the limiter stays static.
   **Iterations 9–10:** during sustained clipping kz·mz·tanh((m − 1)/mz)·zk·clip(y)/L is added to the output:
   zk is the transformer flux without DC (3 Hz HPF), clip(y)/L the normalised clipped signal (−1…+1 on the edges,
   ±1 on the shelves), kz·mz ≈ −7.1, mz = 0.019 (the weight is a "sustained clipping in progress" flag). Physically:
   while the tube clips, the magnetising current flows through a different source impedance, and the shelves of the
   "square" drift in both half-periods (~680 units/s, the same at all levels) — quadrature H2/H4 ~1/f; the sawtooth
   step is spread over the edge (the leading edge is steeper than the trailing one). The reference has no such term on
   short hits.
   **Iteration 31 — cathode charge per 12AU7 half** (diagnostics: after deep clipping the reference shows a tail
   a·e^{−t/80 ms} + b·e^{−t/159 ms}, and the ceiling sags by 7–14 % in the first 50–80 ms of clipping, then rises).
   Each half has its own 4.7k ‖ 50 µF cathode; while the half conducts, it discharges through 4.7k ‖ the tube's rk —
   τ ≈ 80 ms. The half's current ~ the clipped signal of its half + sz·flux (magnetising current; flux is the fa LPF of
   y without DC); the charge s± above the threshold s0 (attack sa = 5.5 ms, discharge st = 80 ms, saturation smax)
   narrows that half's window to L·(1 − s±) (`sim_clone.clip_sag`, CLIP_sph; C++ `Network::nonlinear`, sagP/sagN):
   sk 0.0246, s0 0.746, sz 0.194.
3. **Transformer** — the tube acts as a current source, the output ~ the derivative of the flux: flux z = A(x), A is
   the fa LPF; contribution B[kc·(Fsat(z) − z) + ke·z³/(ze² + z²) + kq·z²/(1 + (z/zq)²)], B is a differentiator
   (fb HPF):
   - Fsat — tanh saturation with bias (zs, bias);
   - ke·z³/(ze² + z²) — initial rise of permeability (LF expansion, cubic at small flux, linear at large flux);
   - kq·z²/(1 + (z/zq)²) — even part of the magnetisation curve (H2 from flux at the low end), zq = 0.1·ze;
   - Σ kf_n·zⁿ/(1 + |z/zb|ⁿ), n = 3..7, zb = 0.3·ze — bounded powers of the flux (H4–H7 at the low end, iteration 7).
4. **HF shelves of the LF knobs** (iteration 7, after the WDF): H = 1 + (g − 1)·s/(s + w),
   g = 1 + (g_max − 1)(1 − exp(−R/r0)) — LF atten +0.08 dB above ~515 Hz, LF boost −0.034 dB above ~280 Hz (no physical
   element found, "grey box").

Fitting: scales (fa, fb, zs, bias, ze) — harmonic balance on the steps (`fit_nonlinear.py`, `fit_rayleigh.py`);
ke, ze refined on material (`fit_expand_material.py`); linear coefficients — **jointly** on sines and real material
(`fit_joint.py`: the nonlinearity's output is linear in the coefficients, the material bases are computed by the clone
simulation `sim_clone.py`; robust, Huber weights of 0.5 dB for harmonics; iteration 7 — material Jacobian with the
limiter enabled, Gauss–Newton). Limiter — `fit_clipper_tube.py`, dynamics — `fit_clipper_widen.py`, the "flux × clipping"
term — `fit_clipper_flux.py`, `fit_clipper_knee.py` (KZSAT=1 ZFORM=y).

### Known discrepancies
- **Even part of the flux on loud lows (diagnostic 71).** The model's H2 at 50–100 Hz is the difference of two large
  antiphase terms (me ∠−90°, kq ∠+90°, each around −47…−52 dBc) that almost cancel each other even at 1 kHz —
  compensating errors. Above +12 dBFS the reference develops an even component in antiphase to the flux H2 that grows
  steeply with level (7–12 dB per 3 dB step), is the same at 50 and 100 Hz and 19–20 dB weaker at 1 kHz, i.e. it depends
  on the signal amplitude after an LPF with a pole in the hundreds of Hz, not on the flux with its ~1 Hz pole. Peaks and
  clipping asymmetry match within 1 %. Plan: replace the kq/me pair with a single mechanism (saturation of a second
  magnetic element driven by w = x/(1 + s/ωc)).
- Drums at +12 with 100 Hz boost at 10: residual −34.4 dB (≤ −40 not met). The limiter dynamics (iteration 8) explain
  the "sine +26 / drums +23 dBFS" difference, but the clipping shape on hits still does not match.
  Rejected: a frequency shelf around the limiter (both directions, including at the node before the transformer), a
  shift of the operating point (from the clipping error and from signal level), delayed error, bypassing the infrasonic
  range, an FIR on the clipping error (limit −31 dB), core saturation, an HF boost before the limiter; an envelope
  detector on the unclipped |y| and on the flux.
- Hot steps with clipping: residual ~−39…−40 dB (target −50).
- H4–H7 before clipping at large flux (100 Hz, +6…+18): 10–20 dB higher in the clone; source — the kc term (Fsat with
  bias).
- Linear part: 218/218 sweeps within tolerance; the shelf on the LF knobs is covered by a "grey box" (iteration 7) and is
  not explained physically.
- A slow (τ ~ 0.3–0.5 s) gain rise at 50 Hz within a step (~0.02–0.04 dB) is not modelled.
- **Even part of the flux curve — compensating errors (diagnostic 46).** The two even flux terms — a saturating square
  kq·z²/(1 + (z/zq)²) and a set of saturating me terms — each give 8–10 dB more H2 with opposite phases (−94° and
  +100°), i.e. they almost cancel. Their incomplete cancellation at 1 kHz at high levels rotates the H2 phase
  (−157° → −114°) and adds H4, while at the low end (50/100 Hz, +15…+18 dBFS) it prevents the H2 dip with a ~180° phase
  rotation that the reference shows. Physically the even part of the magnetisation curve is a single mechanism (bias),
  so the next model version will replace kq + me with one physical term and refit.
  The asymmetry of the peaks in clipping (decreasing with clipping depth: 7 → 0 %) is reproduced by the model.
- **Memory after single LF hits (iteration 52).** Measurement "55 Hz probe half-period after an identical hit of the
  same or opposite polarity, 30/100/300 ms gap": the reference shows no signs of remanence (hysteresis) — its memory
  after a hit is everywhere smaller than the model's; some state in the model decays more slowly (even memory at 300 ms
  is 3–5 dB larger). The model's error on a sharp start of loud lows (flux inrush) grows with attack steepness and
  disappears at attacks ≥ 10 ms; on a single unipolar half-period the model compresses less than the reference (peak
  2–3.6 % higher). Eddy currents (dependence on dφ/dt, i.e. on frequency at the same flux) are not tested by this
  measurement.
- **Flux DC decay: 179 ms in the model vs 159 ms in the reference (iterations 53–60).** The model's extra memory after
  hits is the flux time constant (fa = 0.89 Hz, 179 ms); 159 ms (like the LF time constant of the whole amplifier,
  fh = 1.0006 Hz) removes it and is more accurate on synthetic hits of either polarity, on hit series and on the
  "kick → next quiet hit" interaction (by 4–15 dB). But real drums are ~1 dB worse with 159 ms, single hits too. The
  reason is the LF shape of a real kick: a pitch glide (≈ 120 → 47 Hz) with a negative first half-wave; with a constant
  pitch or a glide starting positive, 159 ms is right. The glide creates a flux offset of one sign, on which the model
  errs in the asymmetric (even) part of the flux curve; the slow decay partly masks this (a compensating error).
  In the code: `Processor::setFluxDecayHz` (0 = the old constant) for testing and a future model version.
- **What exactly separates 179 and 159 ms (iterations 61–62).** The even part of the curve, the "flux × clipping" term
  and the cathode network have no effect. The whole difference lies in the flux response to DC and infrasonic
  content: adding a separate DC path to the flux (a 1 Hz LPF that restores unity DC gain) with 159 ms reproduces 179 ms
  on all classes of hits. The model's linear response below 20 Hz (0.5–40 Hz, small signal) is correct. Small slow
  pulses (flux like that of hits): without a tone 179 ms is more accurate, over a 55 Hz tone 159 ms is. A decay driven by
  the flux swing envelope only gives a compromise. Large slow pulses (flux five times that of hits) are expanded by the
  reference (input ×2 → output ×2.8) while the model stays almost linear; this is outside the range of the material.
  Conclusion: a single-pole linear flux LPF without feedback from the magnetising current is a structural
  simplification; the next step is to solve the flux together with the magnetising current (dφ/dt = v − R·i(φ)).
- **Flux time constant, asymmetry and the even part (iterations 114–133).**
  - On synthetic hits, tones and single pulses the flux memory is 159 ms (six independent confirmations); on real drums
    the model with 159 ms is worse, more so with reversed material polarity. Even at 179 ms reversed polarity is 3.5 dB
    worse: the asymmetric part is fitted to one polarity.
  - No parameter (clipping ceilings, flux curve, even part of tube and core) improves both polarities at once at
    159 ms; a joint refit of 11 parameters makes the main fragment 2.4 dB worse.
  - After a single LF half-period the even part of the model's tail is 10–13 dB larger than the reference's (same
    shape, source — the k2·z² term); neither a flux HPF, nor magnetising-current feedback, nor a proportional branch
    fixes it, and it does not affect material.
  - The DC component of the tube's even part is blocked by the output transformer: it decays in ~180 ms (pole ~1 Hz),
    not 5 Hz as it was in the model (accepted: 1.0 Hz, `physics`; modelVersion 9).
  - The sixth harmonic at 50 Hz around 0 dBFS was 4–5 dB above the reference; the z⁶ term of the magnetisation curve ×2
    (`reference-fit`, modelVersion 9) — within 0.5 dB, material unchanged.
  - Deep clipping (+9…+18 dB above the threshold, LF boost): the fundamental was 0.2–0.9 dB above the reference, growing
    with level — the clipping window expanded without saturating. Saturation m−1 → (m−1)/(1+(m−1)/mc), mc = 0.4
    (`reference-fit`, modelVersion 10): error ≤ 0.11 dB; harmonics and material unchanged (material does not reach this
    region).
  - A very hot input (+17…+20 dBFS) at 300 Hz / 1 kHz / 3 kHz alike: in the reference the third harmonic grows faster,
    the fifth has a dip around +19, the seventh crosses zero around +20; the effect is instantaneous (no memory). An
    addition at the tube input or at the output spoils LF-boosted material; before the EQ (the input stage) it does
    not: material peaks are below the threshold there. Addition c·sign(x)·max(|x|−a0,0)², a0 = 6.75, c = −0.004
    (`reference-fit`, modelVersion 11).
  - Sensitivity of harmonic misses in overload to all 50 scalar parameters (±10 %): only a few matter — the
    "flux × clipping" term (kz and mz act as a product), the z⁶ term (k6), the threshold e0. Version 12: kz ×0.8,
    k6 ×0.9 (`reference-fit`): −8 misses in overload, −3 on ordinary steps; material unchanged.
  - The "flux × clipping" term (`CLIP_kz`) has no effect in the current model version.
  - In the reference a hit after an LF pulse of opposite sign gets more headroom (higher peak), and after one of the
    same sign less; in the model the sign of this interaction is reversed. This is the main candidate for the missing
    mechanism (core saturation depending on the sign of the remaining flux).
    Checked and rejected (on the flux curve and the cathode network): a flux HPF in the cathode-charge path (0…6 Hz) —
    negligible contribution; a reversed sign of the quadratic flux term — breaks H2; the odd part of the biased-core curve
    in all forms (static; without the cubic term — bounded or not; only through a slow flux offset; only above the flux
    of the sine steps). On steady sines the reference has no odd harmonics of this curve in any order (H3/H5/H7); on
    material a static addition improves the residual by 0.1–1 dB, but in the same flux range where it breaks the steps.
    The mechanism remains unknown.
  - **LF second harmonic below the clipping threshold depends only on output level (iterations 170–180).** When H2
    (50 and 100 Hz) is plotted against the output level of the fundamental, all knob positions (flat response, LF/HF
    boost and cut, ±6 dB output) fall on one curve. The node that shapes it sits after the EQ. The model reproduces the
    curve within ±0.7 dB everywhere except the dip: H2 is cancelled by an opposing component (phase like the clipping
    H2), and in the reference the dip comes about 2 dB of output level earlier (+16…+18 dBFS vs +18…+20), the same at
    50 and 100 Hz, i.e. the mechanism is not related to the flux. The apparent "pre-clipping component only with LF
    boost" is an artefact of plotting against input level.
    Rejected: the even part of the limiter's soft knee, including with a slow envelope (gives H4/H6 that the reference
    does not have; breaks drums); an even x² or input-flux term with an envelope before the EQ (breaks H2 with a flat
    response); a larger scale of the even flux part (spoils the H2 of the steps).
    Accepted (modelVersion 13): after the limiter y += HPF₅Hz(k·E·q²), q is a 200 Hz LPF (2nd-order Butterworth) of the
    output, E the envelope of |q| (τ 0.5 s), k = −3·10⁻⁵ (`reference-fit`). The term is set by output level and saturates
    with it; it has no effect at 1 kHz (the reference has no opposing component there). The same term at the tube input
    grew deep in clipping and spoiled its harmonics; driven by the full voltage (no LPF) it spoiled H2 at 1 kHz.
- Aliasing of the reference is not modelled.

### Short hits with deep LF clipping (iterations 205–220, modelVersion 15)
- The error on loud LF hits (LF boost, input +12…+18) is concentrated in loud blocks and in the 60–150 Hz band; it is
  the envelope shape after the hit peak (the clone is ~0.7 dB louder ~30 ms later), not level or phase. The mechanism
  goes through the odd part of the magnetisation curve: at large flux (|z| > 0.4) the target's core delivers less odd
  current, but only on short hits — with sustained clipping (expanded window) this is absent.
- Accepted (modelVersion 15): the odd part of the curve is multiplied by 1 − hoc·S(t)·g, t = (|z| − 0.4)/0.2 (clamped to
  0…1), S = t²(3 − 2t), g = 1 − (m − 1)/0.002 (clamped to 0…1), hoc = 0.1. Plus the dynamics of the clipping window and
  the cathode charge: window attack ×0.5, level smoothing ×1.5, release ×0.5, charge depth ×0.6, charge attack ×2. All
  `reference-fit`. With flux up to 0.4 and no clipping the sound does not change.
- Rejected: magnetising-current feedback onto the flux (including state-dependent on the tube), saturation of the even
  part's envelope, delayed permeability (Rayleigh), flux scaling by frequency, a gain dip after overload, flux reduction
  after deep clipping, attenuation by envelope instead of instantaneous flux.
- The ultra-deep overload regime (flux ~1, input +24) is not fixed by this — a different mechanism, work in progress.

### LF H2 with clipping phase from the output flux (iterations 192–195, 253, modelVersion 19)
- Model 20 (iteration 254): the flux zq is computed from the output before the fh coupling network (implemented as the
  exact inverse bilinear fh HPF of the output after the network, 0.002 Hz leak). The main part of the term is the flux DC
  from asymmetric clipping × the signal (core bias); in model 19 the term saw the output after the network and was
  ~10 dB weaker.
- Diagnostics: the missing second harmonic at 50 Hz near the clipping threshold has an almost constant phase (~60°
  relative to the tube's even part), grows with output between ~15 dBFS and the onset of clipping and exists only at the
  low end (∝ flux).
- Model 19: y += HPF5 Hz(k·AP1(70 Hz)[min(Ez, 5)²·zq²]), zq = LPF 2 Hz(y)·25 (flux, 1 at 50 Hz), Ez is the envelope of
  |zq| (τ 0.5 s), k = −4·10⁻⁶. On model 14 the term was neutral; after the curve corrections 244/245/247 it gains on the
  grid and on held-out points. Also: the bounded z^6 of the even part ×0.9 (iteration 247).

### The z^6 term of the flux series (iteration 245, modelVersion 18)
- The saturation curve contains bounded powers of the flux kf_n z^n / (1 + |z/zb|^n), n = 3..7. Model 18: kf_6 ×1.15.
  Found by a sensitivity check starting from model 17: the only shift that improves the grid, the held-out points and
  the material without changing behaviour in deep clipping.

### Cathode charge threshold (iteration 244, modelVersion 17)
- The cathode charge during clipping starts when the clipped current of a half exceeds a fraction s0 of the threshold.
  Model 17: s0 = 0.597 (was 0.746). A sensitivity check of all fitted parameters (iterations 240, 243) showed the others
  sit in a local minimum; s0 ×0.8 is the only shift without new discrepancies on the grid and on held-out points.

### Sustained clipping flag: continuous clipping (iterations 221–236, modelVersion 16)
- The limiter window expansion m and the features tied to it (curve attenuation at large flux hiw, the "flux ×
  clipping" term kz, the odd-part damping of 219c) used to be driven by an envelope of the clipping level (0.12 s
  attack, 0.1 s release). The envelope accumulates level across gaps, and dense hits (100–150 ms apart) are
  indistinguishable from a continuous sine for it.
- Measurements: on drum rolls and loud drums the reference does not expand the window (best match without expansion),
  on a steady sine the expansion is needed (deep clipping spectrum H2–H7). The expansion and the features compensate each
  other when applied separately (each alone is worse than both variants); intermediate m−1 ≈ 0.01 with a feature
  threshold of 0.003 is the worst case, so the gate must be almost binary.
- Model 16: a gate g ∈ [0, 1] multiplies m − 1. The continuous clipping time T (in blocks of 32 samples) grows while a gap
  without clipping is ≤ 25 ms and the clipping depth (maximum over 25 ms) does not drop below 0.3 of the peak (0.1 s
  hold); otherwise T = 0. g = smoothstep((T − 0.15 s)/0.3 s); causal — from the previous block.
- Unsolved: very deep clipping at +17…+24 dBFS (the 3rd instance of a chain with strong LF boost) — even without window
  expansion the residual is ≈ −27…−35 dB, the error is spread evenly over 40–640 Hz (shape of deep clipping). Rejected:
  long level averaging (the 0.235 s cathode RC), slow attack, a frequency feature (loud lows at 45–67 Hz are
  indistinguishable from a 50 Hz sine), a physical push-pull stage with global feedback (prototype: static knee ~20 dB
  worse than the empirical model).

### LF second harmonic before clipping: a missing component (iterations 187–195)
- The limiter window expansion threshold was raised by 6 % (modelVersion 14): the third harmonic in deep LF clipping is
  determined by this threshold alone; below the clipping threshold the sound does not change.
- Between ~15 dBFS of output and the onset of clipping the target has an extra second-harmonic component at 50 Hz with
  an almost constant phase (~60° relative to the fundamental), growing with output level from −71 to −57 dBc. At 100 Hz
  it is absent (below −80 dBc) — the component is proportional to the output transformer flux, not to voltage.
- Additive terms after the limiter (from voltage, from an envelope, from the clipping level, from flux with a phase
  rotation) do not reproduce the shape of the growth with level (steep rise and saturation near the threshold).
  Conclusion: this is a property of the combined "tube + clipping current + nonlinear core" circuit rather than of a
  separate block; a candidate for solving the output stage jointly instead of adding patches.

## Reference circuit model of the output stage (iteration 36, `core_dsp/reference/pteq_circuit`)

**Status: frozen (groundwork).** The final model is empirical (tube, limiter and transformer flux blocks). The circuit
with values fitted to the reference (iteration 48) gives ~−22 dB in clipping vs −31…−45 for the empirical model.
Findings: the reference's clipping shelves are tilted (τ ≈ 20 ms, tilt grows with level), while the phase of the
fundamental does not shift in clipping — the mechanism acts only while the stage is pinned; neither strong feedback, nor
core saturation, nor coupling charge from grid current in this circuit reproduced it. The ceiling settles
instantaneously (it grows only 0.3–0.7 % in 1 s); after a burst there is a DC tail whose sign changes with level.
Per the project rule "change the structure instead of adding patches": tubes, transformer and feedback are one circuit,
one Newton system.
- Unknowns (6): 12AX7 cathodes (2), centre of the feedback winding, 12AX7 plates (2), EMF of the output transformer
  primary (plate to plate).
- Core: φ' = e; magnetising current i_m(φ) = φ/Lm·(1 + |φ/φs|^q) + a2·φ²/(φs·Lm) inside the loop; load N²·RL; tertiary
  winding (EMF nt·e) through 2×360 Ω to the 12AX7 cathodes, centre through 1 kΩ to ground.
- **Low end (measured, `diag_lf.py`):** the reference rolls off as an exact first-order 1.0006 Hz HPF (0.125–16 Hz, phase
  within 0.1°). The nominal coupling capacitors (0.25 µF/1M) and 12AU7 cathodes (4.7k‖50 µF) as linear loop elements give
  2nd–3rd order with a bump at any feedback depth — refuted by measurement. So they are states driven only by the
  nonlinear part of the currents (coupling — 12AU7 grid current returning through Rg; the half's cathode — the half's
  current minus the small-signal part from grid and plate; DC cathode feedback is kept). The only LF element of the loop
  at small signal is Lm; it is computed from the condition "loop pole = fh = 1.0006 Hz" (pole = 1e3·dim·minor/det of the
  small-signal matrix). Flux = integral of the output voltage → its DC decays in 159 ms (iteration 32) by construction.
- Operating point = schematic: 12AX7 cathode +1.17 V, plate +150 V, 12AU7 cathodes +40.3 V, grids +31 V.
- Speed (reference model): ~0.3 s per 1 s of audio at 192 kHz, 3–4 Newton iterations.
- First run (no fitting): with grid current and coupling state — blocking (output ~0 for 0.5–0.7 s after a hit), which
  the reference does not have; without them the ceiling is higher than the reference's (peaks 19–22 vs 14–17). Fitting —
  `fit_circuit.py`.

### Iterations 36–37: established facts about the reference circuit
- **Hard clipping knee** — 12AU7 grid current (Koren kgr ~5e-4…1.4e-3, physical) against the 12AX7 plate load (200k
  through 0.25 µF) with an input scale gin ≈ 0.18: the 12AX7 stays linear, the limit is the 12AU7 grid at Vgk → 0 (bias
  −9…−12 V). Suppressed grid current (kgr 1e-6, gin 0.34) gives a soft knee from the 12AX7 — rejected.
- **12AX7 datasheet values mu 100, ex 1.4, kp 600:** fitting drifted to mu 444 / ex 0.55 with almost no gain (a flat
  direction) — fixed at datasheet values.
- **Quiescent 12AU7 cathodes per half:** with half imbalance (imb) each half has its own cathode equilibrium; the
  cathodes move relative to their own rest point by a common shift (common-mode current minus quiescent current). A
  common charge towards one potential drifted the operating point and broke the first-order low end (reference
  measurement) — fixed in iteration 37.
- **Small-signal curvature (H3 at quiet levels)** is better described by a tube polynomial OUTSIDE the loop (pre=2) —
  drums +0 −49.2 vs −44.4 dB with the circuit's tube curvature. Open question: where it physically arises (before the
  12AX7 grids?).
- **Unsolved:** clipping shape on a hit (drums +12 −27 dB vs −48 for the empirical model): the reference's shelf
  asymmetry Lp/Ln ≈ 1.14, the circuit's output offset before clipping, shelf droop.
- Simulation: `sim_clone.load_constants` by default places the limiter in the tube (`CLIP_pos = "tube"`, as in C++).
- **Asymmetry of the clipping ceilings (iteration 38)** is the key to clipping: reference 100 Hz 0.94 → 1.00, 50 Hz
  0.97 → 1.03 (sign change), 1 kHz 1.000; without it the empirical model drops to the circuit's level. Working
  hypothesis: DC bias of the output transformer (half imbalance) + core saturation at clipping levels. The output load is
  probably a bridging one (~10 kΩ): with it the pre-clipping behaviour matches the empirical model (+6 dBFS −48 dB).

## Quality modes: Render and Live (iterations 39–41)
- **Render** — the network at an internal rate ≥ 352.8 kHz (×8 at 44.1/48 kHz), a WDF tree, the exact time-domain model.
  It defines the plug-in's sound; optimisations do not change it (checked by a byte-exact comparison with the previous
  build).
- **Live** — internal rate 96 kHz (×2). To sound like Render rather than "the same circuit at 96 kHz", Live changes only
  the discretisation; the physics stays the same:
  - the derivative branch of the transformer saturation (an HPF with a 100 kHz pole — above Nyquist) is scaled so that
    the LF slope of its digital response ~ jω/(2K·fs) matches the response at the Render rate (otherwise the saturation
    branch is 3.4 % louder and the error grows with level);
  - the output LPF (63 kHz pole) and the fractional delay correction are replaced by one FIR (16 taps) fitted by least
    squares to the complex response of these filters at the Render rate over 0–22 kHz;
  - the linear part of the EQ (network, shelves, bell) goes through an FIR pre-correction (64 taps) before the
    nonlinearity, C = H_Render / H_Live. Both responses are computed analytically: a digital WDF network with the
    bilinear transform is the analog network at s = j·2fs·tan(πf/fs), with impedances in the same topology;
  - in Live the network itself is computed not as a WDF tree but as an equivalent 5th-order IIR: the network's H(s) as
    polynomials from the topology (5 reactive elements; branch current through a zA/(zA+zB) divider, common factors
    cancelled analytically), then the substitution s = 2fs(1 − z⁻¹)/(1 + z⁻¹). Match with the WDF tree — down to −178 dB.
- Live latency is 8 host samples longer (the centres of the two FIRs) and is reported to the host.
- Accuracy of Live vs Render on real material: −93…−96 dB (worst fragment) with default knobs, LF and HF boost; at
  extreme knob positions ≥ −70 dB (narrow 16 kHz resonance). Aliasing plays no role here (the inharmonic components of
  the error are −105…−137 dB).
- CPU load (stereo, 48 kHz, 128-sample buffer): Render 12.7 %, Live 3.25 % of a core. Stereo resampling runs as one SIMD
  pass for both channels. The nonlinearity (~1.6 % in Live) is limited by the latency of the sequential chain of
  computations, not by memory.

## Extra features (not in the hardware; with default values the processing path is unchanged)
- **Drive.** A factor g = 10^(drive/20) at the input before the whole nonlinear part: input stage, tube, output
  transformer core, limiter, output second harmonic. The inverse factor 1/g follows it, delayed by the plug-in latency,
  so a small signal passes unchanged (the impulse response at +12 dB matches 0 dB down to −60 dB). The passive network is
  linear, so g is equivalent to the level at the unit's input with the output trimmed back. Limits −12…+24 dB (±12 before
  12.12; the right half of the knob travel is 0…+24, the left half −12…0): outside the range of the nonlinearity tables
  the model switches to the exact functions, and the tube saturates along its own curve (tanh grid limiting) rather than
  by digital clipping. Changes are smoothed (the full range in ~50 ms).
- **Mix.** y = d + (w − d)·mix, where d is the input delayed by the reported latency (integer samples). There is no comb
  filtering at 50 %: the response matches the calculation within ±0.05 dB up to 19 kHz at 44.1/48/96 kHz.
- **Stereo modes.** Mid/Side: M = (L + R)/2, S = (L − R)/2. Both channels are processed (CPU load as in Stereo), and the
  unselected part is replaced by the delayed dry one. Left/Right: the other channel is the delayed input. Switching
  modes takes three stages: the output crossfades to the dry signal (10 ms), the model input is re-encoded smoothly
  (30 ms) and the output returns (20 ms). The model is not reset: a reset caused a transient burst with strong LF boost.
- **EQ curve on the analyzer** — the impulse response of the same model (a separate instance, 48 kHz, Live, 1e−4
  impulse, 32768 samples) at the current knobs and Mix. It is not a formula-based approximation.

## Smooth display and the end of a knob glide (31.12)
- Window: `VBlankAttachment` instead of a 30 Hz timer; `AnalyzerReader` reads the sound at an even pace; the ballistics follow the real
  frame time; `ModelMeter` (a thread of the editor) measures the curve and the harmonics, the window only takes finished results and
  glides the curve to them (20 ms). `tools/ui_bench.cpp` (target `pteq_ui_bench`, macOS): turning a knob 16 -> 60 frames/s, no late frames.
- Processor: when the glide reaches the target, the rest of the block is processed in one piece. It used to go on in two-sample steps with a
  full design each: up to 230 % of the block time at 2048 samples, now 8 %. Test "a knob arriving at its target costs one design".
