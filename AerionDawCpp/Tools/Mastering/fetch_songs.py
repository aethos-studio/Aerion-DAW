"""Downloads the clips in songs.csv out of the FMA dataset's zip file, without the other 100 GB."""
import bz2, csv, io, os, struct, sys, threading, time, urllib.request, zipfile
from concurrent.futures import ThreadPoolExecutor

URL = "https://os.unil.cloud.switch.ch/fma/fma_large.zip"
MOST = 3_000_000


class Remote(io.RawIOBase):
    def __init__(self):
        with urllib.request.urlopen(urllib.request.Request(URL, method="HEAD"), timeout=30) as r:
            self.size = int(r.headers["Content-Length"])
        self.at = 0

    def seekable(self): return True
    def readable(self): return True
    def tell(self): return self.at

    def seek(self, to, how=0):
        self.at = to if how == 0 else self.at + to if how == 1 else self.size + to
        return self.at

    def readinto(self, b):
        n = min(len(b), self.size - self.at)
        if n <= 0:
            return 0
        d = fetch(self.at, self.at + n)
        b[:len(d)] = d
        self.at += len(d)
        return len(d)


def fetch(start, end):
    for k in range(5):
        try:
            with urllib.request.urlopen(urllib.request.Request(URL, headers={"Range": f"bytes={start}-{end - 1}"}), timeout=60) as r:
                return r.read()
        except OSError:
            if k == 4:
                raise
            time.sleep(1 + k)


def main(songs, out):
    zipped = zipfile.ZipFile(io.BufferedReader(Remote(), 16 << 20))
    inside = {os.path.basename(i.filename): i for i in zipped.infolist()}

    def one(row):
        track = int(row["fma_track"])
        info, path = inside.get(f"{track:06d}.mp3"), os.path.join(out, row["style"], f"{track:06d}.mp3")
        if os.path.exists(path):
            return True
        if info is None or info.file_size > MOST or info.compress_type not in (zipfile.ZIP_STORED, zipfile.ZIP_BZIP2):
            return False
        d = fetch(info.header_offset, info.header_offset + info.compress_size + 400)
        name, extra = struct.unpack("<HH", d[26:30])
        d = d[30 + name + extra:][:info.compress_size]
        if info.compress_type == zipfile.ZIP_BZIP2:
            d = bz2.BZ2Decompressor().decompress(d, MOST)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "wb") as f:
            f.write(d)
        return True

    with open(songs, encoding="utf8") as f:
        rows = list(csv.DictReader(f))
    with ThreadPoolExecutor(8) as pool:
        print(sum(pool.map(one, rows)), "of", len(rows), "clips")


if __name__ == "__main__":
    main(*sys.argv[1:3])
