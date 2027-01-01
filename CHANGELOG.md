# Changelog

## 1.0.3 — 2027-01-01
- Turning a knob no longer overloads the audio thread with large buffers (possible dropouts at 2048 samples). With the
  knobs at rest the sound is unchanged.
- The window moves in step with the screen: the spectrum stays smooth while a knob is turned and for any buffer size.
- After a non-finite input sample (from a broken source upstream) or an absurd level the plug-in plays on normally; it used to
  stay broken until it was reloaded. Damaged values in a saved state take the default instead of breaking the sound.

## 1.0.2 — 2026-12-28
- Windows 10/11 x64 (beta): VST3 and CLAP, nothing else to install. Please report problems in
  [Issues](https://github.com/Zhekich123/peq1/issues).
- After a project was loaded, Drive, Mix and the stereo mode could glide from their defaults to the saved values during
  the first moments of playback or of a render. The saved values now apply from the first sample. With these controls at
  their defaults the sound is exactly the same as in 1.0.1.

## 1.0.1 — 2026-12-25
- The plug-in is now called **Kern-PEQ1** (it was `peq1`). The plug-in identity did not change: saved projects open
  with the new version. Delete the old `peq1` files when updating, so the plug-in is not listed twice.
- Turning any knob no longer crackles: the knobs glide smoothly to the new position (about 15 ms). With the knobs at
  rest the sound is exactly the same as in 1.0.0.
- The Kernlab mark in the window.
- macOS archive: CLAP added.

## 1.0.0 — 2026-12-12
First release.
- Sound model 20: passive LC network, tube make-up stage and output transformer, solved as one circuit;
  level-dependent harmonics, saturation and stage memory.
- Drive −12…+24 dB with level compensation; Mix; Stereo / Mid / Side / Left / Right modes.
- Spectrum analyzer with the EQ curve, H2–H7 harmonics meter.
- Live / Render quality modes.
- macOS 11+ universal (Apple Silicon + Intel): VST3 and AU.
- Linux x86_64: VST3 and CLAP. Windows is coming.
