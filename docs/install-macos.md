# Installing on macOS (11 Big Sur or later, Apple Silicon and Intel)

No administrator rights needed.

1. Download and unzip `Kern-PEQ1-1.0.1-macOS.zip`.
2. Quit your DAW.
3. In Finder choose **Go → Go to Folder…** (Shift+Cmd+G), paste the path and copy the file there:

   | File | Destination | For |
   |---|---|---|
   | `Kern-PEQ1.component` | `~/Library/Audio/Plug-Ins/Components/` | Audio Unit: Logic Pro, GarageBand, MainStage |
   | `Kern-PEQ1.vst3` | `~/Library/Audio/Plug-Ins/VST3/` | VST3: Ableton Live, Cubase, Studio One, REAPER, Bitwig and others |
   | `Kern-PEQ1.clap` | `~/Library/Audio/Plug-Ins/CLAP/` | CLAP: Bitwig, REAPER (optional) |

   Create the folder if it does not exist. Replace any older version.

   **Updating from 1.0.0:** the plug-in was called `peq1` before. Delete `peq1.component` and `peq1.vst3` from the
   same folders, so the old and the new copy do not both show up. Saved projects open with the new version and sound
   the same (the plug-in identity did not change).
4. **Remove the quarantine flag.** This is required if the archive came from the internet, a messenger or AirDrop:
   the plug-in is not signed with an Apple certificate, so macOS will block it. Open
   Applications → Utilities → **Terminal** and run:

   ```
   xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/Components/Kern-PEQ1.component
   xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/VST3/Kern-PEQ1.vst3
   xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/CLAP/Kern-PEQ1.clap
   ```
5. Start your DAW. The plug-in is listed under manufacturer **Kernlab**, name **Kern-PEQ1**.

## If Logic does not show the plug-in
- Logic Pro → Settings → **Plug-in Manager** → select Kern-PEQ1 → **Reset & Rescan Selection**.
- Or check it in Terminal **on the Mac itself** (this does not work over SSH):
  `auval -v aufx Pq1a Acln` should end with "AU VALIDATION SUCCEEDED".

## Uninstalling
Delete `Kern-PEQ1.component`, `Kern-PEQ1.vst3` and `Kern-PEQ1.clap` from the same folders.
