# Zeb00m plan

A lightweight Windows music editor for making mashups and adding new parts to existing songs. It should be at least as easy to use as FL Studio.

1. **Test separation and agree on the layout.** Compare separation tools on real songs, and review a clickable mockup of the main screen.
2. **Build the mashup editor.** Import songs, split them into tracks, then cut, move, loop and layer parts. Match tempo and key, save projects, export WAV and MP3.
   - **Search and preview:** find YouTube songs and play them inside the editor, in YouTube's own player. No downloading or conversion, because YouTube's terms don't allow it.
   - **Automatic import:** choose a folder, and new audio files saved there appear in the editor, ready to separate.
   - **Free music search:** search libraries that allow downloads and remixing, and add songs in one click. Show each song's licence.
3. **Add new parts.** Drum pattern grid, piano roll with built-in sounds, microphone recording.
4. **Polish from real use.** Fix what slows editing down and package an installer. Audio interface support follows later.

## Technical choices

- **Audio engine:** Tracktion Engine (C++20, a JUCE module), under the GPL or a commercial licence. It has no interface of its own, so the interface is ours to build.
- **Separation:** undecided until the step 1 listening test. Paid options are allowed. The app should treat the separation tool as replaceable.

### Separation candidates (checked 2027-01-01)

| Option | Cost | Runs | Notes |
|---|---|---|---|
| [Demucs](https://github.com/adefossez/demucs) | Free | On the PC | Vocals, drums, bass, other. Its author calls piano separation weak and no longer actively develops it. The code is MIT; the licence of the model weights is unclear. |
| [Music.ai](https://music.ai/pricing/) | $0.07 per minute listed for musical stems, pay as you go | Online | Bass, drums, guitars, keys, piano, strings, vocals, wind. Confirm whether the price is per stem. |
| [LALAL.AI](https://www.lalal.ai/pricing/) Pro | $15 a month billed yearly ($180) | Online or on the PC | API access needs the Pro plan. |

## Mockup

`docs/mockup/main-screen.dc.html` is the source of the clickable mockup. It needs the design canvas it was made in to run.
