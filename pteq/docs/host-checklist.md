# pteq — manual checks in hosts

Before "done": pluginval at strictness 10 on all three platforms (CI) and a manual run through this list in every host.
Record the date, host version, OS, format (VST3 / CLAP / AU) and the result; for any bug found — first a test, then the fix.

Hosts: REAPER, Bitwig (Linux / Windows / macOS), Ableton Live, Cubase, Studio One (Windows / macOS), Logic Pro (AU),
Ardour (Linux).

## Checklist
1. **Load / unload**: insert, remove, insert again; 10 cycles without leaks or crashes.
2. **Project**: save with non-default positions of all knobs and Quality = Render; close, reopen — parameters and sound
   match (render before and after ≤ −120 dB).
3. **Old project**: open a project saved before the Quality parameter existed — Render mode, sound unchanged.
4. **Automation**: every parameter (except Quality, which is not automatable) — write and read an envelope; no clicks
   and no "stuck" values.
5. **Sample rate and buffer on the fly**: 44.1 → 48 → 96 → 192 kHz and buffer 32 → 2048 during playback; no crashes,
   latency is reported again.
6. **Offline render = real time**: export and real-time recording of the same fragment — difference ≤ −120 dB
   (in both Quality modes).
7. **Latency (PDC)**: a track with the plug-in and one without on the same material — the sum in antiphase cancels down
   to noise (Live and Render; after changing Quality the latency is updated).
8. **Mono / stereo**: insert on a mono and a stereo track; a mono signal on a stereo track gives identical channels.
9. **Bypass**: host bypass, Master Bypass and Power during playback — no clicks, latency is kept.
10. **Load**: ≥ 50 instances in one project (Live), playback without dropouts; record the host's CPU %.
11. **Window**: open / close, scaling, several windows at once; changing Quality with the window open.
12. **Changing Quality during playback**: Live ↔ Render — no crashes, a short pause is acceptable.
13. **Mix**: 0 % — the signal is as without the plug-in but with the same latency (no comb filtering when summed with a dry
    copy); turning and automating 0 ↔ 100 % — no clicks.
14. **Drive**: double-click / detent returns to 0 dB (middle of the travel); −12 … +24 dB during playback — no clicks,
    loudness roughly constant, saturation audibly increases; a project with an old Drive value opens with the same value
    in dB.
15. **Stereo Mode**: Stereo / Mid / Side / Left / Right on a stereo track — the unprocessed part passes unchanged and
    without offset; switching during playback without clicks; on a mono track the mode does not break the sound.
16. **Analyzer**: with the window open, the input and output spectra and the EQ curve follow the knobs; with the window
    closed the CPU load is the same as without the analyzer.

## Results
| Date | Host, version | OS | Format | Items | Result / notes |
|---|---|---|---|---|---|
