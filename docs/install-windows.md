# Installing on Windows 10/11 (x64)

> The Windows build is on its way. It will appear on the releases page as `Kern-PEQ1-1.0.1-Windows-x64.zip`.

1. Unzip `Kern-PEQ1-1.0.1-Windows-x64.zip`.
2. Quit your DAW.
3. Copy the `Kern-PEQ1.vst3` folder to `C:\Program Files\Common Files\VST3\`.
   Windows will ask for administrator confirmation: this is the standard VST3 folder shared by all programs.
4. Start your DAW and rescan plug-ins if it does not do so on its own:
   - Ableton Live: Settings → Plug-Ins → Rescan;
   - Cubase: Studio → VST Plug-in Manager → refresh;
   - Studio One: Options → Locations → VST Plug-ins → Reset Blocklist, then restart;
   - REAPER: Options → Preferences → Plug-ins → VST → Re-scan.
5. The plug-in is listed under manufacturer **Kernlab**, name **Kern-PEQ1**.

If Windows SmartScreen or your antivirus warns about an unknown publisher, that is because the plug-in is not
signed with a commercial certificate. Allow the file manually.

**Uninstalling:** delete `C:\Program Files\Common Files\VST3\Kern-PEQ1.vst3`.
