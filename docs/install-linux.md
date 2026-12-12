# Installing on Linux (x86_64)

> The Linux build is on its way. It will appear on the releases page as `peq1-1.0.0-linux.tar.gz`.

1. Unpack the archive: `tar xzf peq1-1.0.0-linux.tar.gz`
2. Copy the plug-in to your user VST3 folder (no root needed):

   ```
   mkdir -p ~/.vst3
   cp -r peq1.vst3 ~/.vst3/
   ```
   To install for all users, use `/usr/lib/vst3/` (with sudo).
3. Start your DAW (REAPER, Bitwig, Ardour) and rescan plug-ins. The plug-in is listed as **Kernlab → peq1**.

Required system libraries (usually already installed): `libfreetype6`, `libx11-6`, `libxext6`, `libxrandr2`,
`libxcursor1`, `libxinerama1`, `libasound2`. On Ubuntu/Debian:
`sudo apt install libfreetype6 libx11-6 libxext6 libxrandr2 libxcursor1 libxinerama1 libasound2`.

**Uninstalling:** `rm -r ~/.vst3/peq1.vst3`
