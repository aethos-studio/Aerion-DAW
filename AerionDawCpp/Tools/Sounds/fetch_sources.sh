#!/usr/bin/env bash
# Fetches the public-domain (CC0) recordings, and the violin of the University
# of Iowa (free "for any projects, without restrictions"), the Aetheris Suite's sounds are
# made from, each at a fixed commit and only the folders that are used.
#
#   fetch_sources.sh <folder> [name ...]          all of them, or only those named
#   AerionBench --make-sounds=<folder>,<output>   then makes the sounds
set -euo pipefail
to="${1:?folder}"; shift; mkdir -p "$to"; only=" $* "

fetch() {   # name, repository, commit, folders (none: everything)
    local name="$1" repo="$2" commit="$3"; shift 3
    [[ "$only" == "  " || "$only" == *" $name "* ]] || return 0
    git init -q "$to/$name"
    git -C "$to/$name" config core.longpaths true
    git -C "$to/$name" config core.autocrlf false
    if (( $# )); then
        git -C "$to/$name" config core.sparseCheckout true
        mkdir -p "$to/$name/.git/info"; printf '%s\n' '/LICENSE*' '/README*' "$@" > "$to/$name/.git/info/sparse-checkout"
    fi
    git -C "$to/$name" config remote.origin.url "https://github.com/$repo.git"
    git -C "$to/$name" config remote.origin.promisor true
    git -C "$to/$name" config remote.origin.partialclonefilter blob:none
    git -C "$to/$name" fetch -q --depth 1 --filter=blob:none origin "$commit"
    git -C "$to/$name" checkout -q FETCH_HEAD
    echo "$name $(git -C "$to/$name" rev-parse HEAD)"
}

fetch big-rusty-drums   sfzinstruments/karoryfer.big-rusty-drums f07ce00df34a46b6b08375be56fe116cf15782bc
fetch unruly-drums      sfzinstruments/karoryfer.unruly-drums    9bf75c2a1392f190cd1c264645653629f0b3a097
fetch growlybass        sfzinstruments/karoryfer.growlybass      4f483268fc66b5a6d5781d421c0d11b8d08d3fc6
fetch fsbs-guitar       freepats/electric-guitar-FSBS-direct     4c1d54601836c3e1a262b0bb0f3dea0c0a881ad3
fetch spanish-guitar    freepats/spanish-classical-guitar        6f4eb1b092acc88f5448cea1a0001bd07b971af8
fetch bagpipe           freepats/bagpipe                         496f2f6e82f226d650e270c0f0ad5febbebec249
fetch shinyguitar       sfzinstruments/karoryfer.shinyguitar     57243cca85277dbcc120ce17c6178032f93c80f3 '/Samples/acoustic/'
fetch pastabass         sfzinstruments/karoryfer.pastabass       90135cd026db5d4fa0fe538240b4203f085f5244 '/samples/fetuccine/'
fetch legato-vocal      sfzinstruments/legato_vocal_tutorial     fac6461ee4c7f498b23246eced644616fa58d2ec 'vowel_sustain/'
fetch cithara-barbarica sfzinstruments/cithara-barbarica         a47c10dc4a26538a8a56d31d3436488138292ca2
fetch VCSL              sgossner/VCSL                            7f9e4b50cf48d03092cbcb8091c77bc67cd81409 \
    '/Chordophones/Zithers/Grand Piano, Steinway B/Sus/' '/Chordophones/Zithers/Grand Piano, Steinway B/Rel/' '/Chordophones/Zithers/Upright Piano, Knight/' \
    'Folk Harp/' 'Strumstick/' 'Frame Drum/' 'Baroque Soprano Recorder/' 'Baroque Tenor Recorder/' 'Baroque Alto Recorder/' 'Ocarina, Typical/' 'Hand Chimes/' \
    '/Idiophones/Friction Idiophones/Wine Glasses/Sustains/' '/Idiophones/Struck Idiophones/Vibraphone/Bowed/' \
    '/Membranophones/Other Membranophones/Ocean Drum/' '/Membranophones/Struck Membranophones/Bass Drum 2/'
fetch VSCO-2-CE         sgossner/VSCO-2-CE                       52ceb8232052f43e60090dbdccc6eff7d0252ac2 \
    '/Strings/Solo Violin/' '/Woodwinds/Flute/' '/Strings/Violin Section/susVib/' '/Strings/Viola Section/susvib/' '/Strings/Cello Section/susvib/' '/Strings/Solo Contrabass/SusVib/' '/Brass/F Horn/sus/'

# The violin is no repository: single files, checked against the sums below.
if [[ "$only" == "  " || "$only" == *" iowa-violin "* ]]; then
    mkdir -p "$to/iowa-violin"
    while read -r sum name; do
        curl -sSf --retry 5 --retry-all-errors --max-time 300 -o "$to/iowa-violin/$name" "https://theremin.music.uiowa.edu/sound%20files/MIS/Strings/violin2012/$name"
        echo "$sum  $to/iowa-violin/$name" | sha256sum -c --quiet
    done <<'FILES'
9ac0be4bc744a838d7416a03457b464a9b4b60275fef0f2fc19c38639af44bcb Violin.arco.ff.sulA.A4B4.stereo.aif
1ed3691fd65ab2a2b2b27fd47e17de1ac7e0e76540bee6e67344fbfb68a1bb67 Violin.arco.ff.sulA.C5B5.stereo.aif
7052bc05a21e40932ff450e7d9b48484b690ea773662060756d4d31d5eaa9553 Violin.arco.ff.sulA.C6Ab6.stereo.aif
9d1448d8b97f3ff8723e66c7f9ddb9fc0ab4a4b985fd86103791f7890d26d65a Violin.arco.ff.sulD.C5B5.stereo.aif
7b750924777e725ea93a3f5ce3999ccc8374f4dd751c4c96399b6a7039aa8943 Violin.arco.ff.sulD.C6.stereo.aif
b0074febf2bdec3b2ee261fb1649a93f4dc531323dd4b16dd9b384587b770739 Violin.arco.ff.sulD.D4B4.stereo.aif
05d6e6b28ab97df69a06b51230ce8a22bb52e678a68822a22b4e300f876ee63b Violin.arco.ff.sulE.C6B6.stereo.aif
7ea4089bc7dbc82f22a2ea6a8403a6e1ac0aa42368759c7b870011fad8aabd5a Violin.arco.ff.sulE.C7E7.stereo.aif
f8a6874a917f13909a839c6f5acd409403a9e120af168da138c42f8ac186ff8c Violin.arco.ff.sulE.E5B5.stereo.aif
39421149d07c8d58d80586f652eb0ceb5ee9af3265ff6925cda7fa5f7caadf7c Violin.arco.ff.sulG.C4B4.stereo.aif
a2a1e40d631252740f3eb6379cde9126895e51d7963d513342dc761357295ec5 Violin.arco.ff.sulG.C5D5.stereo.aif
634f3ab1d239af33e2edf1042b7b42f7a039a8bd2d293584d5961c1a2272ab52 Violin.arco.ff.sulG.G3B3.stereo.aif
3c86ca8f9b131e655d385a22bcf0f6056d8ddccc76fc57ae9245b43d6f9313ab Violin.arco.mf.sulA.A4B4.stereo.aif
f46c3549d18ef0ff5a7f7098f0330b5f268b1a0cb9898cad86360a9363dba67b Violin.arco.mf.sulA.C5B5.stereo.aif
72aaef32a2d0b923c1c0a0f89f994401d76bc60d016e02be8e1ea923a0ac7fed Violin.arco.mf.sulA.C6Bb6.stereo.aif
746ec4eff84c2738cf13df74c28cd31dad2537fc8c2e4f7df033ca9dfdf31151 Violin.arco.mf.sulD.C5B5.stereo.aif
15544848c15daac1d60aa0b93fd1d8521233ee10bf94f81254fe96884013348e Violin.arco.mf.sulD.C6D6.stereo.aif
cefaf6fc1b2f4f619711980f94a08cff5505c8e0f2b89da6154d101d84a67cdf Violin.arco.mf.sulD.D4B4.stereo.aif
ab1fe868de555f072158a51b5e400ed239df5b0149cc6b7fa5ce9423621f8dd4 Violin.arco.mf.sulE.C6B6.stereo.aif
deb6fb0c94c22a007ad08cdf8878df0a9b3ac458d23e1a56630360d6b33e5b58 Violin.arco.mf.sulE.C7E7.stereo.aif
7789a063d2f29f43613b11921f83fc9849fa380423f3130ad28b4ea872cde316 Violin.arco.mf.sulE.E5B5.stereo.aif
6ff89358785a216cad44a4cf54790d897553ce154dacdf69ba295d2457c02061 Violin.arco.mf.sulG.C4B5.stereo.aif
4a1fdc09a342a0a7ce3f9b12535dc2864a9fedfdc849001530c8601889b99cbc Violin.arco.mf.sulG.C5F5.stereo.aif
228f3d6be024f37c3d7a9935f0a2d57895f0cda666a6c4fc671af18ede8b07d6 Violin.arco.mf.sulG.G3B3.stereo.aif
FILES
    echo "iowa-violin $(ls "$to/iowa-violin" | wc -l) files"
fi
