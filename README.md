# Zeb00m

A lightweight music editor for Windows, for making mashups and adding new parts to songs. See [the plan](docs/PLAN.md).

## Get it

Every push builds and tests the app on Windows. Open the newest green run under **Actions > Windows build** and download **Zeb00m-Windows**. Unzip it and run `Zeb00m.exe`.

## Build it

Needs CMake and Visual Studio's C++ tools. Check out [Tracktion Engine](https://github.com/Tracktion/tracktion_engine) with its submodules at the commit in `engine-version.txt`, then:

```
cmake -S . -B build -DTRACKTION_DIR=path/to/tracktion_engine
cmake --build build --config Release
```

To run the tests: `Zeb00m --selftest tests/songs --separate --fast`. They drive the real window and write screenshots to `selftest-output`.

## Licence

AGPL v3, because the app is built on JUCE (AGPL v3) and Tracktion Engine (GPL v3) under their open source licences.
