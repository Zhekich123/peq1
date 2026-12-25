# Installing on Linux (x86_64)

Download `Kern-PEQ1-1.0.1-Linux-x86_64.zip` from the [releases page](https://github.com/Zhekich123/peq1/releases/tag/v1.0.1).
The archive contains the VST3 (`Kern-PEQ1.vst3`) and CLAP (`Kern-PEQ1.clap`) versions.

1. Unpack the archive: `unzip Kern-PEQ1-1.0.1-Linux-x86_64.zip`
2. Copy the plug-in to your user VST3 folder (no root needed):

   ```
   mkdir -p ~/.vst3
   cp -r Kern-PEQ1.vst3 ~/.vst3/
   ```
   To install for all users, use `/usr/lib/vst3/` (with sudo).

   For CLAP hosts (Bitwig, REAPER): `mkdir -p ~/.clap && cp Kern-PEQ1.clap ~/.clap/`
   Updating from 1.0.0: the plug-in was called `peq1` before; remove `~/.vst3/peq1.vst3` and `~/.clap/peq1.clap`.
3. Start your DAW (REAPER, Bitwig, Ardour) and rescan plug-ins. The plug-in is listed as **Kernlab → Kern-PEQ1**.

Required system libraries (usually already installed): `libfreetype6`, `libx11-6`, `libxext6`, `libxrandr2`,
`libxcursor1`, `libxinerama1`, `libasound2`. On Ubuntu/Debian:
`sudo apt install libfreetype6 libx11-6 libxext6 libxrandr2 libxcursor1 libxinerama1 libasound2`.

**Uninstalling:** `rm -r ~/.vst3/Kern-PEQ1.vst3 ~/.clap/Kern-PEQ1.clap`
