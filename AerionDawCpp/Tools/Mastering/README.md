# What the mastering plugin has learned

`songs.csv` lists 711 songs from the [Free Music Archive dataset](https://github.com/mdeff/fma)
(Defferrard, Benzi, Vandergheynst, Bresson, 2017). All are public domain or under a Creative Commons
licence that allows any use. Aerion contains none of this music, only numbers measured from it.

1. `python3 fetch_songs.py songs.csv clips` downloads the 30-second clips (about 730 MB).
2. Turn them into FLAC, keeping a folder for each style (needs ffmpeg):
   `cd clips && for f in */*.mp3; do ffmpeg -i "$f" -sample_fmt s16 "${f%.mp3}.flac"; done`
3. `AerionBench --measure-music=clips > music.csv` measures them with the plugin's own code.
4. `python3 train_styles.py songs.csv music.csv ../../Source/Devices/MasteringModel.h` learns from them.
   With `--check` it only prints how well it does on artists it has not heard.

Whenever `Master::measure` changes, do steps 3 and 4 again.
