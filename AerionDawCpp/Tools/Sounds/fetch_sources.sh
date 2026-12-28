#!/usr/bin/env bash
# Fetches the public-domain (CC0) recordings the Aetheris Suite's sounds are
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
fetch cithara-barbarica sfzinstruments/cithara-barbarica         a47c10dc4a26538a8a56d31d3436488138292ca2
fetch VCSL              sgossner/VCSL                            7f9e4b50cf48d03092cbcb8091c77bc67cd81409 \
    'Folk Harp/' 'Strumstick/' 'Frame Drum/' 'Baroque Soprano Recorder/' 'Baroque Tenor Recorder/' 'Baroque Alto Recorder/' 'Ocarina, Typical/' 'Hand Chimes/' \
    '/Idiophones/Friction Idiophones/Wine Glasses/Sustains/' '/Idiophones/Struck Idiophones/Vibraphone/Bowed/' \
    '/Membranophones/Other Membranophones/Ocean Drum/' '/Membranophones/Struck Membranophones/Bass Drum 2/'
fetch VSCO-2-CE         sgossner/VSCO-2-CE                       52ceb8232052f43e60090dbdccc6eff7d0252ac2 \
    '/Strings/Solo Violin/' '/Woodwinds/Flute/' '/Strings/Violin Section/susVib/' '/Strings/Viola Section/susvib/' '/Strings/Cello Section/susvib/' '/Brass/F Horn/sus/'
