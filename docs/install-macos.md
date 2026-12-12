# Installing on macOS (11 Big Sur or later, Apple Silicon and Intel)

No administrator rights needed.

1. Download and unzip `peq1-1.0.0-macos.zip`.
2. Quit your DAW.
3. In Finder choose **Go → Go to Folder…** (Shift+Cmd+G), paste the path and copy the file there:

   | File | Destination | For |
   |---|---|---|
   | `peq1.component` | `~/Library/Audio/Plug-Ins/Components/` | Audio Unit: Logic Pro, GarageBand, MainStage |
   | `peq1.vst3` | `~/Library/Audio/Plug-Ins/VST3/` | VST3: Ableton Live, Cubase, Studio One, REAPER, Bitwig and others |

   Create the folder if it does not exist. Replace any older version.
4. **Remove the quarantine flag.** This is required if the archive came from the internet, a messenger or AirDrop:
   the plug-in is not signed with an Apple certificate, so macOS will block it. Open
   Applications → Utilities → **Terminal** and run:

   ```
   xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/Components/peq1.component
   xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/VST3/peq1.vst3
   ```
5. Start your DAW. The plug-in is listed under manufacturer **Kernlab**, name **peq1**.

## If Logic does not show the plug-in
- Logic Pro → Settings → **Plug-in Manager** → select peq1 → **Reset & Rescan Selection**.
- Or check it in Terminal **on the Mac itself** (this does not work over SSH):
  `auval -v aufx Pq1a Acln` should end with "AU VALIDATION SUCCEEDED".

## Uninstalling
Delete `peq1.component` and `peq1.vst3` from the same folders.
