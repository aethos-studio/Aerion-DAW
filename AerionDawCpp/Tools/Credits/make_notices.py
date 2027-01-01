"""Gathers the full licence texts of everything CREDITS.md names into
THIRD-PARTY-LICENSES.txt at the root of the repository.

    python make_notices.py <tracktion_engine source> <nam_core source> <onnxruntime package> <folder with the other texts>

The last folder holds the texts that are not in those trees, by the names used
below: cinzel, figtree, jetbrains and inter (github.com/google/fonts, OFL.txt), bravura
(github.com/steinbergmedia/bravura, redist/OFL.txt), lgpl
and agpl (github.com/spdx/license-list-data), demucs, efficientat and basicpitch with
basicpitch-notice (their repositories) and vcsl (the CC0 text).
Run it again when a library is updated."""
import pathlib, re, sys

tracktion, nam, ort, other = map(pathlib.Path, sys.argv[1:5])
root = pathlib.Path(__file__).resolve().parents[3]
juce, third = tracktion / "modules/juce/modules", tracktion / "modules/3rd_party"
graphics, codecs = juce / "juce_graphics", juce / "juce_audio_formats/codecs"

def text(path):
    return path.read_text(encoding="utf-8", errors="replace").replace("\r\n", "\n").strip("\n")

def head(path, first, last):
    """The licence in a source file's opening comment, without comment marks."""
    s = text(path)
    a = s.index(first)
    s = s[a:s.index(last, a) + len(last)]
    return "\n".join(re.sub(r"^\s*(//|\*\*|\*)? ?", "", line).rstrip() for line in s.split("\n"))

mit = text(nam / "LICENSE").split("\n\n", 2)[2]   # the words, without Steven Atkinson's name

parts = [
    ("JUCE 8", "Copyright (c) Raw Material Software Limited. Used under the GNU Affero General Public License v3.", text(other / "agpl.txt")),
    ("Tracktion Engine 3.2, VST 3 SDK, ASIO SDK", "Copyright (c) Tracktion Software Corporation; (c) Steinberg Media Technologies GmbH.\nUsed under the GNU General Public License v3, the licence of Aerion itself: see the file LICENSE.", ""),
    ("SoundTouch", "Copyright (c) Olli Parviainen. GNU Lesser General Public License v2.1 or later.\nIts source code is part of Tracktion Engine: https://github.com/Tracktion/tracktion_engine", text(other / "lgpl.txt")),
    ("ONNX Runtime", "The notices of the parts inside it are in ONNXRuntime-ThirdPartyNotices.txt, installed next to this file.", text(ort / "LICENSE")),
    ("NeuralAmpModelerCore", "", text(nam / "LICENSE")),
    ("Eigen", "The source code is at https://gitlab.com/libeigen/eigen", text(nam / "Dependencies/eigen/COPYING.MPL2")),
    ("JSON for Modern C++", "Copyright (c) 2013-2025 Niels Lohmann. MIT License.", mit),
    ("FLAC", "", text(codecs / "flac/Flac Licence.txt")),
    ("Ogg Vorbis", "", text(codecs / "oggvorbis/Ogg Vorbis Licence.txt")),
    ("libjpeg", "This software is based in part on the work of the Independent JPEG Group.", text(graphics / "image_formats/jpglib/README")),
    ("libpng", "", text(graphics / "image_formats/pnglib/LICENSE")),
    ("zlib", "", text(juce / "juce_core/zip/zlib/README")),
    ("HarfBuzz", "", text(graphics / "fonts/harfbuzz/COPYING")),
    ("SheenBidi", "", text(graphics / "unicode/sheenbidi/LICENSE")),
    ("CHOC", "", text(third / "choc/LICENSE.md")),
    ("crill", "Copyright (c) 2022 Timur Doumler and Fabian Renn-Giles", text(third / "crill/LICENSE.txt")),
    ("NanoRange", "Copyright (c) 2018 Tristan Brindle. Boost Software License 1.0: the text is under crill, above.", ""),
    ("expected", "Written by Sy Brand. Public domain, CC0 1.0: the text is under The recordings, below.", ""),
    ("libsamplerate", "", "Copyright (c) 2002-2016, Erik de Castro Lopo <erikd@mega-nerd.com>\nAll rights reserved.\n\n"
        "Redistribution and use in source and binary forms, with or without\nmodification, are permitted provided that the following conditions are\nmet:\n\n"
        "1. Redistributions of source code must retain the above copyright notice,\n   this list of conditions and the following disclaimer.\n\n"
        "2. Redistributions in binary form must reproduce the above copyright\n   notice, this list of conditions and the following disclaimer in the\n   documentation and/or other materials provided with the distribution.\n\n"
        "THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS \"AS\nIS\" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED\nTO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A\nPARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT\nHOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,\nSPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED\nTO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR\nPROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF\nLIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING\nNEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS\nSOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE."),
    ("magic_enum", "Copyright (c) 2019-2023 Daniil Goncharov. MIT License.", mit),
    ("MPMCQueue", "", head(third / "rigtorp/MPMCQueue.h", "Copyright (c) 2020", "SOFTWARE.")),
    ("rpmalloc", "", head(third / "rpmalloc/rpmalloc.h", "rpmalloc.h", "without any restrictions.")),
    ("Basic Pitch (model)", "", text(other / "basicpitch-notice.txt") + "\n\n" + text(other / "basicpitch.txt")),
    ("HTDemucs (model)", "Converted to the ONNX format by Aethos Studio.", text(other / "demucs.txt")),
    ("EfficientAT (model)", "Converted to the ONNX format by Aethos Studio.", text(other / "efficientat.txt")),
    ("The recordings of the Aetheris Suite",
     "Big Rusty Drums, Unruly Drums, Growlybass, Pastabass, Shinyguitar, Cithara Barbarica: Karoryfer Samples, https://github.com/sfzinstruments\n"
     "Legato Vocal Tutorial: https://github.com/sfzinstruments/legato_vocal_tutorial\n"
     "Electric Guitar FSBS (direct), Spanish Classical Guitar, Bagpipe (played by Gilles Sadowski): FreePats, https://github.com/freepats\n"
     "VSCO 2 Community Edition, Versilian Community Sample Library: Versilian Studios, https://github.com/sgossner\n"
     "Public domain, CC0 1.0. Selected, trimmed, tuned and levelled by Aethos Studio.\n"
     "Musical Instrument Samples, violin: University of Iowa Electronic Music Studios, Lawrence Fritts, https://theremin.music.uiowa.edu\n"
     'Not CC0: "may be downloaded and used for any projects, without restrictions". Treated in the same way.', text(other / "vcsl.txt")),
    ("Cinzel (font)", "", text(other / "cinzel.txt")),
    ("Figtree (font, manual)", "", text(other / "figtree.txt")),
    ("JetBrains Mono (font)", "", text(other / "jetbrains.txt")),
    ("Inter (font)", "", text(other / "inter.txt")),
    ("Bravura (font)", "", text(other / "bravura.txt")),
]

line = "=" * 78
out = ["AERION DAW: LICENCES OF THE WORK OF OTHERS", "",
       "Aerion DAW is free software under the GNU General Public License v3 (file LICENSE).",
       "What each part below is used for is told in CREDITS.md.", ""]
out += [f"  {i:2}. {name}" for i, (name, _, _) in enumerate(parts, 1)]
for i, (name, note, body) in enumerate(parts, 1):
    out += ["", line, f"{i}. {name}", line, ""] + ([note, ""] if note else []) + ([body] if body else [])
(root / "THIRD-PARTY-LICENSES.txt").write_text("\n".join(out).rstrip() + "\n", encoding="utf-8", newline="\n")
print(len(parts), "parts")
