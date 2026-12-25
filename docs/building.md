# Building from source

You need CMake 3.22 or later, a C++20 compiler and Git. Libraries are included as submodules:
JUCE 8 (AGPLv3), chowdsp_wdf (BSD-3), clap-juce-extensions (MIT), Catch2 (BSL-1.0).

```
git clone --recursive <this repository's URL>
cd peq1
```

## macOS (Xcode Command Line Tools)
A universal build (Apple Silicon + Intel, macOS 11+) is set up in CMakeLists.txt.
```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target pteq_VST3 pteq_AU --parallel
A=build/pteq/pteq_artefacts/Release
codesign --force -s - "$A/VST3/Kern-PEQ1.vst3" "$A/AU/Kern-PEQ1.component"
```

## Windows (Visual Studio 2022 with "Desktop development with C++")
```
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --target pteq_VST3
```
Output: `build\pteq\pteq_artefacts\Release\VST3\Kern-PEQ1.vst3`.

## Linux (Ubuntu/Debian)
```
sudo apt install build-essential cmake git libasound2-dev libx11-dev libxext-dev libxrandr-dev \
  libxinerama-dev libxcursor-dev libxcomposite-dev libfreetype-dev libfontconfig1-dev libgl1-mesa-dev
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target pteq_VST3 --parallel
```
Output: `build/pteq/pteq_artefacts/Release/VST3/Kern-PEQ1.vst3`.

## Tests
```
cmake --build build --target pteq_tests pteq_plugin_tests --parallel
ctest --test-dir build -C Release --output-on-failure
```
`pteq_tests` compares the sound with the "golden" renders of every model version (`pteq/tests/golden`, ≤ −120 dB),
checks that the audio thread never allocates memory, and checks that the Live and Render modes match.
