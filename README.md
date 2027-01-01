# Zeb00m

A lightweight music editor for Windows, for making mashups and adding new parts to songs. See [the plan](docs/PLAN.md).

## Get it

Every push builds and tests the app on Windows. Open the newest green run under **Actions > Windows build** and download **Zeb00m-Setup.exe**. Run it to install or update Zeb00m. It isn't signed, so Windows may warn you first: click **More info**, then **Run anyway**.

To run the app without installing it, download **Zeb00m-Windows** instead, unzip it and run `Zeb00m.exe`.

## Build it

Needs CMake, Visual Studio's C++ tools and the WebView2 package, which plays YouTube previews (`nuget install Microsoft.Web.WebView2 -Version 1.0.3485.44 -OutputDirectory webview2`). Check out [Tracktion Engine](https://github.com/Tracktion/tracktion_engine) with its submodules at the commit in `engine-version.txt`, then:

```
cmake -S . -B build -DTRACKTION_DIR=path/to/tracktion_engine -DJUCE_WEBVIEW2_PACKAGE_LOCATION=path/to/webview2
cmake --build build --config Release
```

To make the installer, see the top of `installer/Zeb00m.iss`.

To run the tests: `Zeb00m --selftest tests/songs --separate --fast`. They drive the real window and write screenshots to `selftest-output`.

## YouTube search

Search needs your own free Google API key. Click **Search YouTube** in the app and follow the steps there. The key is saved in the app's settings on your PC. Never put one in this repository, which is public. See [privacy](docs/PRIVACY.md).

## Licence

AGPL v3, because the app is built on JUCE (AGPL v3) and Tracktion Engine (GPL v3) under their open source licences.
