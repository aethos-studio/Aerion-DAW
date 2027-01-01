# Open source credits

Aerion DAW stands on the work of other people. This page names everything in Aerion, and in its plugins, the Aetheris Suite, that somebody else made: code, recordings, AI models and fonts. It also says what we used to build it.

Aerion itself is free software under the [GNU General Public License v3](LICENSE). The full licence texts of everything below are in [THIRD-PARTY-LICENSES.txt](THIRD-PARTY-LICENSES.txt), which is installed with Aerion.

Is something missing or wrong? Please [open an issue](https://github.com/aethos-studio/Aerion-DAW/issues) and we will correct it.

## Code inside Aerion

| Project | By | Licence | What Aerion uses it for |
|---|---|---|---|
| [JUCE 8](https://juce.com) | Raw Material Software Limited | AGPL v3 | Windows, drawing, audio devices, plugin hosting: the ground everything stands on |
| [Tracktion Engine 3.2](https://github.com/Tracktion/tracktion_engine) | Tracktion Software Corporation | GPL v3 | Tracks, clips, playback, recording, automation and rendering |
| [SoundTouch](https://www.surina.net/soundtouch/) | Olli Parviainen | LGPL v2.1 or later | Time-stretching and pitch-shifting |
| [VST 3 SDK](https://github.com/steinbergmedia/vst3sdk) | Steinberg Media Technologies GmbH | GPL v3 | Hosting VST3 plugins, and the VST3 versions of the Aetheris Suite |
| [ASIO SDK](https://www.steinberg.net/developers/) | Steinberg Media Technologies GmbH | GPL v3 | ASIO audio devices on Windows |
| [ONNX Runtime](https://onnxruntime.ai) | Microsoft Corporation | MIT | Runs the AI models on your own computer |
| [NeuralAmpModelerCore](https://github.com/sdatkinson/NeuralAmpModelerCore) | Steven Atkinson | MIT | Plays amp captures (.nam files) in Ironmaw |
| [Eigen](https://eigen.tuxfamily.org) | The Eigen authors | MPL 2.0 | Mathematics for the amp captures |
| [JSON for Modern C++](https://github.com/nlohmann/json) | Niels Lohmann | MIT | Reads the amp captures |

Aerion changes Tracktion Engine in four small places. The changes are in [AerionDawCpp/Patches](AerionDawCpp/Patches).

These come inside JUCE and Tracktion Engine:

| Project | By | Licence | Used for |
|---|---|---|---|
| FLAC | Josh Coalson, Xiph.Org Foundation | BSD | FLAC files |
| Ogg Vorbis | Xiph.Org Foundation | BSD | Ogg files |
| libjpeg | Independent JPEG Group | IJG | JPEG pictures |
| libpng | The PNG Reference Library Authors | libpng licence | PNG pictures |
| zlib | Jean-loup Gailly and Mark Adler | zlib | Compression |
| HarfBuzz | The HarfBuzz authors | Old MIT | Text layout |
| SheenBidi | Muhammad Tayyab Akram | Apache 2.0 | Right-to-left text |
| CHOC | Tracktion Corporation | ISC | Small building blocks |
| crill | Timur Doumler and Fabian Renn-Giles | Boost | Passing data safely to the audio thread |
| expected | Sy Brand | CC0 | Error handling |
| libsamplerate | Erik de Castro Lopo | BSD | Changing sample rates |
| magic_enum | Daniil Goncharov | MIT | Names of settings |
| NanoRange | Tristan Brindle | Boost | Lists |
| MPMCQueue | Erik Rigtorp | MIT | Passing work between threads |
| rpmalloc | Mattias Jansson | Public domain | Memory |

Some more third-party code lies in the source trees of JUCE and Tracktion Engine but is switched off in Aerion, for example LV2 hosting and the Airwindows effects.

## AI models

They run on your own computer, and only when you ask for them.

| Model | By | Licence | Used for |
|---|---|---|---|
| [Basic Pitch](https://github.com/spotify/basic-pitch) | Spotify AB | Apache 2.0 | Convert to MIDI |
| [HTDemucs, Demucs v4](https://github.com/facebookresearch/demucs) | Meta Platforms, Inc. | MIT | Separate Stems. We converted it to the ONNX format |
| [EfficientAT](https://github.com/fschmid56/EfficientAT) | Florian Schmid, Khaled Koutini and Gerhard Widmer, Johannes Kepler University Linz | MIT | Break Down Song. We converted it to the ONNX format |

Refract, the assistant, can also talk to an online AI service of your choice, with your own key. Nothing of those services is part of Aerion.

## The Aetheris Suite

**The plugins are our own code**, written for Aerion on top of JUCE. The one exception is the playing of amp captures in Ironmaw, which is NeuralAmpModelerCore, named above. No captures come with Aerion.

**The recordings are not ours.** Musicians gave them to the public domain (CC0 1.0); the University of Iowa lets anyone use its violin "for any projects, without restrictions". Neither we nor you owe them a credit, but they deserve one. We selected, trimmed, tuned and levelled their recordings:

| Library | By | Heard in |
|---|---|---|
| [Big Rusty Drums](https://github.com/sfzinstruments/karoryfer.big-rusty-drums) | Karoryfer Samples | Thunderhide |
| [Unruly Drums](https://github.com/sfzinstruments/karoryfer.unruly-drums) | Karoryfer Samples | Thunderhide |
| [Growlybass](https://github.com/sfzinstruments/karoryfer.growlybass) | Karoryfer Samples | Grimroot |
| [Electric Guitar FSBS (direct)](https://github.com/freepats/electric-guitar-FSBS-direct) | FreePats | Ravenstring |
| [Spanish Classical Guitar](https://github.com/freepats/spanish-classical-guitar) | FreePats | Ravenstring |
| [Shinyguitar](https://github.com/sfzinstruments/karoryfer.shinyguitar) | Karoryfer Samples | Ravenstring |
| [Pastabass](https://github.com/sfzinstruments/karoryfer.pastabass) | Karoryfer Samples | Grimroot |
| [Bagpipe](https://github.com/freepats/bagpipe) | FreePats, played by Gilles Sadowski | Feywind |
| [Legato Vocal Tutorial](https://github.com/sfzinstruments/legato_vocal_tutorial) | sfzinstruments | Veilwalker |
| [Musical Instrument Samples: Violin](https://theremin.music.uiowa.edu/MISviolin2012.html) | University of Iowa, Lawrence Fritts | Feywind, Veilwalker |
| [Cithara Barbarica](https://github.com/sfzinstruments/cithara-barbarica) | Karoryfer Samples | Feywind, Veilwalker |
| [VSCO 2 Community Edition](https://github.com/sgossner/VSCO-2-CE) | Versilian Studios | Feywind, Veilwalker |
| [Versilian Community Sample Library](https://github.com/sgossner/VCSL) | Versilian Studios | Feywind, Ivorygrave, Veilwalker |

**The beats, riffs, journeys and presets** were written for Aerion.

**The pictures** of drums, amps, basses, guitars and landscapes were rendered with Aerion's own program, in [AerionDawCpp/Tools/SuiteArt](AerionDawCpp/Tools/SuiteArt). The suite's logo belongs to Aethos Studio.

## Knowledge

No code was copied for these, but the ideas are other people's:

- **Key detection** uses the key profiles measured by Carol Krumhansl and Edward Kessler (1982).
- **Pitch tracking** follows the YIN method by Alain de Cheveigné and Hideki Kawahara (2002).
- **The filters** in the suite use the trapezoidal state variable form described by Andrew Simper (Cytomic).
- **The reverbs** are feedback delay networks, an idea that goes back to Manfred Schroeder, Michael Gerzon and Jean-Marc Jot.
- **Loudness** is measured as the recommendations ITU-R BS.1770 and EBU R 128 describe.
- **Stormcrest** learned what styles of music sound like from about 700 openly licensed songs of the [Free Music Archive dataset](https://github.com/mdeff/fma) by Michaël Defferrard, Kirell Benzi, Pierre Vandergheynst and Xavier Bresson (2017). Aerion holds only numbers measured from them, no music. [The songs and their artists](AerionDawCpp/Tools/Mastering/songs.csv)

## Fonts

All under the SIL Open Font License 1.1.

- [Cinzel](https://github.com/NDISCOVER/Cinzel), by the Cinzel Project Authors: Aerion and the manual
- [Figtree](https://github.com/erikdkennedy/figtree), by the Figtree Project Authors: the manual
- [JetBrains Mono](https://github.com/JetBrains/JetBrainsMono), by the JetBrains Mono Project Authors: Aerion on Linux and the manual
- [Inter](https://github.com/rsms/inter), by the Inter Project Authors: Aerion on Linux
- [Bravura](https://github.com/steinbergmedia/bravura), by Steinberg Media Technologies: the notes and signs of the Score

## Tools we build with

These are not part of what you install:

- CMake, NSIS, Python and Git
- doctest, by Viktor Kirilov (MIT), which comes with Tracktion Engine
- PyTorch, torchaudio, Demucs, einops, Julius, NumPy, ONNX and others, to convert the HTDemucs and EfficientAT models ([the full list](AerionDawCpp/Tools/LocalAI/requirements-export.txt))
- Rubber Band, by Particular Programs Ltd (GPL v2 or later), only in a test program that compares ways of shifting pitch

**AI assistants** helped to write Aerion: Claude (Anthropic) and Cursor. Much of the code, the plugins and this documentation was written with them, directed by Aethos Studio. The commits they had a part in name them.

## Trademarks

ASIO and VST are trademarks of Steinberg Media Technologies GmbH. JUCE is a trademark of Raw Material Software Limited. All other names belong to their owners. Naming them here does not mean that they endorse Aerion.
