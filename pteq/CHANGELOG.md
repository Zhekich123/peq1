# pteq — changes to sound and parameters

## 1.0.3 (2027-01-01, no new model version)
- Turning a knob no longer overloads the audio thread: when the value arrived in the middle of a block, the network was designed
  again every two samples up to the end of the block, and a block of 2048 samples took over twice the time there is for it
  (dropouts). Now it is designed once. With the knobs at rest the sound is unchanged (golden files pass).
- The window is drawn in step with the screen. The EQ curve and the harmonics are measured on a thread of their own, so the
  spectrum keeps moving while a knob is turned, and it moves evenly for any buffer size.
- After a non-finite input sample (from a broken source upstream) or an absurd level the plug-in plays on normally; it used to
  stay broken until it was reloaded. Damaged values in a saved state take the default instead of breaking the sound.

## 1.0.2 (2026-12-28, no new model version)
- Drive, Mix and the stereo mode saved in a project apply from the first sample after loading; before, they glided from the
  defaults. With the defaults the sound is unchanged (golden files pass).

## 1.0.1 (2026-12-25, no new model version)
- Knob moves are click-free: the knob values glide to the new position (about 15 ms) and the network follows in small
  steps, the output level ramps smoothly. Before, every change was applied in one step per block and dragging a knob
  crackled. With the knobs at rest the sound is byte-identical to 1.0.0 (golden files pass).
- The Kernlab mark in the top strip of the window.

## Drive up to +24 dB (2026-12-12, no new model version)
- The Drive range is extended from ±12 to −12…+24 dB, so the tube can be pushed into clearly audible saturation at normal
  levels (0 dBFS, Drive +24: THD ≈ 12 %, output level still compensated). The centre (0 dB, middle of the travel,
  detent) is the stock behaviour; the default sound and saved values do not change.
- The knob scale is non-uniform: the left half is −12…0, the right half 0…+24. Automation recorded earlier in the right
  half now gives twice the Drive (values in saved projects are stored in dB and do not change).

## modelVersion 20 (2026-12-12)
- The LF second-harmonic term of version 19 is computed from the output flux BEFORE the output coupling network, together
  with the DC component of asymmetric clipping (core bias), as the model intends; in 19 it saw the signal after the
  network and was about 10 dB weaker. 50 Hz sines near the clipping threshold are another ~1 dB closer, H2 within
  tolerance +2 points.
- Projects saved with 19 sound as before.

## modelVersion 19 (2026-12-11)
- The bounded sixth-power term of the even part of the curve ×0.9.
- New output term: an LF second harmonic that depends on the output flux, with the clipping phase (70 Hz allpass); it
  grows near the limiting threshold and saturates with it. Fewer H2 discrepancies on loud LF sines, 50 Hz sines ~1 dB
  closer.
- Material and quiet levels unchanged; CPU load +0.03 % of a core. New instances get 19; projects with 18 and below sound
  as before.

## modelVersion 18 (2026-12-11)
- The sixth-power term of the bounded flux series in the saturation curve ×1.15. Fewer discrepancies in the high
  harmonics (H4, H6) on loud LF sines; material and quiet levels unchanged. New instances get 18; projects with 17 and
  below sound as before.

## modelVersion 17 (2026-12-11)
- The cathode charge threshold during clipping is lowered by 20 % (0.746 → 0.597 of the limiting threshold): the charge
  starts at a smaller overload. Fewer harmonic discrepancies on loud sines; material and quiet levels unchanged.
  New instances get 17; projects with 16 and below sound as before.

## modelVersion 16 (2026-12-11)
- The limiter window expansion and the sustained-clipping features tied to it engage only with CONTINUOUS clipping
  without a drop in depth (gate: clipping without gaps longer than 25 ms and without the depth falling below 0.3 of the
  recent peak; opens after 0.15 s, ramps over 0.3 s). On decaying hits and dense rolls the window no longer expands.
- The sound changes only with very deep clipping of loud hits (+18…+24 dBFS inside the unit). Harmonics on the
  measurement grid, material and quiet levels unchanged. New instances get 16; projects with 15 and below sound as before.

## HARMONICS button (2026-12-11)
- The HARMONICS button next to SPECTRUM shows and hides the harmonics panel; its state is saved in the project.
  When the panel is hidden, harmonics are not computed.

## Taller analyzer (2026-12-11)
- Analyzer window 190 → 260 px, EQ curve scale ±24 dB: the curve stays inside the window at maximum boosts.
  The harmonics panel moved to the top centre (where the curve is always low).

## Harmonics panel in the analyzer (2026-12-11)
- A corner of the analyzer shows harmonics H2…H7 (dBc) and THD of a 100 Hz tone at the current input level with the
  current knobs, Drive and Mix. They are computed by a separate copy of the model on the UI thread (only when knobs or
  level change); the audio thread is not loaded.

## Smoother analyzer (2026-12-11)
- The spectrum is smoothed in frequency (Gaussian window ~1/6 octave) and drawn with Bézier curves without sharp corners;
  in time it uses smooth ballistics (~50 ms up, ~12 dB/s down) instead of instant jumps. The sound does not change.

## modelVersion 15 (2026-12-11) — new instances
- Loud short LF hits with deep limiting: the odd part of the core curve is weakened at large flux (only on short hits),
  and the dynamics of the limiter window and the cathode charge are faster. At moderate levels (core flux up to 0.4, no
  limiting) the sound is unchanged.
- Projects saved with modelVersion 14 and earlier open with their previous sound (golden files v1–v14 unchanged).

## Hardware-style interface (2026-12-11)
- The sound does not change (golden files of all versions pass).
- Front panel palette of the unit: dark grey-green "hammertone" panel, white silkscreen, black fluted knobs, frequency
  selectors as rectangular "barrel" knobs, ATTEN SEL as a "beak" pointer, toggles with red lamps, rack ears and screws.
- The spectrum analyzer sits on top, above the panel; the stereo mode and the SPECTRUM button are in the strip above the
  analyzer.
- The quality switch is removed from the window: always Live (Render's accuracy is indistinguishable by ear,
  −93…−96 dB). The parameter stays hidden for compatibility: projects saved in Render open with their previous sound.

## Extra features and new interface (2026-12-10) — default sound unchanged
- New parameters (new IDs; old projects do not have them — default values, sound byte-identical, modelVersion does not
  change): **Mix** 0–100 % (default 100; the dry signal is delayed by exactly the plug-in latency), **Drive** −12…+12 dB
  (default 0 — stock behaviour; gain before the whole nonlinear part and the inverse after it — changes saturation, not
  loudness), **Stereo Mode** Stereo / Mid / Side / Left / Right (the unprocessed part passes unchanged with the same
  latency; switching modes is a smooth click-free transition).
- Interface: vector-drawn (sharp on Retina), fixed size 950 × 300 with a spectrum analyzer below (950 × 490, hidden with
  the SPECTRUM button): input and output spectrum and the EQ curve at the current knobs. The analysis runs on the UI
  thread; with the window closed (or the analyzer hidden) the CPU load does not change. The raster panel graphics
  (ui/assets) are no longer used.

## modelVersion 14
- Limiting window expansion threshold ×1.06: the third harmonic in deep LF limiting is more accurate. Below the limiting
  threshold the sound does not change; saved projects sound as before.

## modelVersion 13 (2026-12-07) — version for new instances
- Based on 12: after the limiter a weak pure second harmonic of the low-frequency part of the output is added (200 Hz LPF;
  its size grows with level, with a 0.5 s envelope — it barely acts on short hits). The dip of the LF second harmonic
  before limiting comes earlier, as in the reference. Difference from version 12 on synthetic signals: −95 dB with a flat
  response and −63 dB with LF boost. Projects with versions 1–12 sound as before.

## All model versions (2026-12-06): output LPF at host rates above 50 kHz
- At 88.2/96/176.4/192 kHz the output has a linear-phase LPF with the reference's shape (−3 dB around 25 kHz, −67 dB at
  30 kHz): it removes ultrasound above ~25 kHz. The plug-in latency is longer at these rates (96 kHz: +128 samples,
  1.3 ms; the DAW compensates). Up to 20 kHz the sound is the same (±0.03 dB at 20 kHz, ≤ 0.005 dB up to 15 kHz). At
  44.1/48 kHz nothing changes.

## modelVersion 12 (2026-12-06) — version for new instances
- Based on 11: the sixth-power term of the magnetisation curve ×0.9 and the "flux × limiting" term (magnetising current
  while the tube limits) ×0.8. Changes harmonics in LF overload (above ~0 dBFS); on normal material the model's accuracy
  does not change (within 0.01 dB). Projects with versions 1–11 sound as before.

## modelVersion 11 (2026-12-05)
- Based on 10: the input stage before the EQ gets a soft odd limiting above a threshold (|x| > 6.75, around +16.6 dBFS
  peak): c·sign(x)·(|x| − 6.75)², c = −0.004. Changes only a very hot input (H5/H7 at +17…+20 dBFS); below the threshold
  the sound is the same. Projects with versions 1–10 sound as before.

## modelVersion 10 (2026-12-05)
- Based on 9: the limiting window expansion under sustained overload saturates (m−1 → (m−1)/(1+(m−1)/0.4)) — in deep
  limiting the fundamental no longer grows more than it should (it was up to +0.9 dB). Below the limiting threshold the
  sound is the same. Projects with versions 1–9 sound as before.

## modelVersion 9 (2026-12-05)
- Based on 8: (1) the DC component of the tube's even part is blocked by the output transformer — a 1 Hz HPF instead of
  5 Hz (the slow even component after loud LF signals decays in about 180 ms, like the transformer flux); (2) the
  sixth-power term of the magnetisation curve is twice as strong — less sixth harmonic at 50 Hz around 0 dBFS.
  Projects with versions 1–8 sound as before.

## modelVersion 8 (2026-12-04)
- Based on 7: the even part of the tube is a piecewise-linear curve with step 0.05 (linear interpolation, a node at zero)
  instead of separate |x| terms: the quiet second harmonic (below −30 dBFS) is constant with level, around −107 dBc.
  Projects with versions 1–7 sound as before.

## modelVersion 7 (2026-12-04)
- Based on 5: a bounded sixth-power term is added to the output transformer's magnetisation curve — less sixth harmonic
  at low frequencies below the limiting threshold. Projects with versions 1–6 sound as before.

## modelVersion 6 (2026-12-04) — candidate, never given to new instances
- Limiter window dynamics with cathode charge through an LPF. Kept in the code for comparison.

## modelVersion 5 (2026-12-04)
- Harder limiter knee in the tube (behaviour on loud LF hits).

## modelVersion 4 (2026-12-04)
- The even part of the magnetisation curve is a biased saturation (DC bias) instead of a set of separate terms.

## modelVersion 3 (2026-12-04)
- The multiplier of the even part of the magnetisation curve depends on a slow envelope of the signal amplitude.

## modelVersion 2 (2026-12-03)
- Refined even part of the tube (H2/H4 on loud 1 kHz steps).

## modelVersion 1 (2026-12-01)
- `modelVersion` is written to the state (1 — the current model).
- New parameter **Quality** (`quality`): Live / Render, not automatable.
  - **Render** — the previous sound (the network at ≥ 352.8 kHz), byte-identical to previous builds.
  - **Live** — internal rate 96 kHz with corrections towards the Render response; differs from Render by −93…−98 dB on
    material; latency a few samples shorter (reported to the host); CPU load about four times lower.
- New instances are created in **Live** mode. Projects saved before the parameter existed (no such entry in the state)
  open in **Render** — their sound does not change.
- Mode switching runs on the message thread (re-preparation with processing suspended); the audio thread calls nothing.
