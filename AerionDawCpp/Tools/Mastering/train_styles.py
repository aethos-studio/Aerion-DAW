"""Learns from measured songs what each style sounds like, how to recognise it, and how
much of a song's difference from its style is a fault rather than the song itself.
Needs only Python. See README.md."""
import csv, math, random, statistics as st, sys
from multiprocessing import Pool

STYLES = ["rock", "metal", "pop", "hiphop", "electronic", "acoustic", "cinematic"]   # in the plugin's order
TONE, WIDTH, PUNCH, TRAITS = slice(1, 11), slice(11, 15), slice(15, 19), slice(19, 33)
FOLDS = 7
clip = lambda x, a: max(-a, min(a, x))


def read(songs, music):
    with open(songs, encoding="utf8") as f:
        artist = {int(r["fma_track"]): r["artist_id"] for r in csv.DictReader(f)}
    with open(music, encoding="utf8") as f:
        return [(STYLES.index(r[0]), artist[int(r[1])], [float(x) for x in r[2:]]) for r in csv.reader(f)]


def fault(rng, size):
    """A tone balance gone wrong: tilted, bent, one hump, and a little of everything."""
    tilt, bend, hump, at = rng.gauss(0, 2 * size), rng.gauss(0, 1.5 * size), rng.gauss(0, 1.5 * size), rng.uniform(0, 9)
    f = [tilt * (i - 5) / 5 + bend * ((i - 5) / 5) ** 2 + hump * math.exp(-(i - at) ** 2 / 1.2) + rng.gauss(0, 0.8 * size) for i in range(10)]
    middle = sum(f[2:8]) / 6
    return [x - middle for x in f]


def unfinished(v, rng, size=1.0, width=True):
    v = list(v)
    for i, f in enumerate(fault(rng, size)):
        v[1 + i] += f
    if width:
        d = rng.gauss(-1, 2)
        for i in range(11, 15):
            v[i] += d
    return v


def heard(v):   # what the style is recognised by; the plugin does the same
    return [max(-40.0, x) for x in v[TONE]] + [clip(x + 12, 18) - 12 for x in v[WIDTH]] + v[TRAITS]


def recogniser(rows, keep=0.08):
    rng = random.Random(1)
    X, Y = [], []
    for s, _, v in rows:
        for c in range(3):
            X.append(heard(v if c == 0 else unfinished(v, rng)))
            Y.append(s)
    n, k = len(X[0]), len(STYLES)
    mean = [st.fmean(x[i] for x in X) for i in range(n)]
    spread = [st.pstdev([x[i] for x in X]) or 1.0 for i in range(n)]
    X = [[(a - m) / s for a, m, s in zip(x, mean, spread)] + [1.0] for x in X]
    fair = [len(Y) / k / Y.count(c) for c in range(k)]
    W, V = [[0.0] * (n + 1) for _ in range(k)], [[0.0] * (n + 1) for _ in range(k)]
    for _ in range(260):
        G = [[0.0] * (n + 1) for _ in range(k)]
        for x, y in zip(X, Y):
            p = softmax([sum(map(float.__mul__, w, x)) for w in W])
            for c in range(k):
                g = (p[c] - (c == y)) * fair[y]
                for i, a in enumerate(x):
                    G[c][i] += g * a
        for c in range(k):
            for i in range(n + 1):
                V[c][i] = 0.9 * V[c][i] - 0.35 * (G[c][i] / len(X) + (keep * W[c][i] if i < n else 0))
                W[c][i] += V[c][i]
    return mean, spread, W


def softmax(z):
    top = max(z)
    e = [math.exp(a - top) for a in z]
    return [a / sum(e) for a in e]


def chances(model, v):
    mean, spread, W = model
    x = [clip((a - m) / s, 4) for a, m, s in zip(heard(v), mean, spread)] + [1.0]
    return softmax([sum(a * b for a, b in zip(w, x)) for w in W])


def typical(rows):
    """The middle song of every style, and half the range that the middle half of them covers."""
    out = []
    for s in range(len(STYLES)):
        V = [v for c, _, v in rows if c == s and v[0] > -20]
        q = lambda i, p: sorted(v[i] for v in V)[int((len(V) - 1) * p)]
        out.append(([q(i, 0.5) for i in range(19)], [(q(i, 0.75) - q(i, 0.25)) / 2 for i in range(19)]))
    return out


def blend(styles, p):
    return [sum(a * s[0][i] for a, s in zip(p, styles)) for i in range(19)]


def corrector(rows, model, styles, keep=0.02):
    """Ridge regression from the distance to the style to the fault that was put in."""
    rng = random.Random(3)
    n = 11
    A, B = [[0.0] * n for _ in range(n)], [[0.0] * 10 for _ in range(n)]
    size = [0.0] * n
    X, Y = [], []
    for _, _, v in rows:
        for _ in range(5):
            f = fault(rng, rng.choice((0.5, 1, 1.5, 2.5)))
            u = list(v)
            for i in range(10):
                u[1 + i] += f[i]
            t = blend(styles, chances(model, u))
            X.append([clip(t[1 + i] - u[1 + i], 12) for i in range(10)] + [1.0])
            Y.append([-a for a in f])
    size = [math.sqrt(st.fmean(x[i] ** 2 for x in X)) for i in range(n)]
    for x, y in zip(X, Y):
        x = [a / s for a, s in zip(x, size)]
        for i in range(n):
            for j in range(n): A[i][j] += x[i] * x[j]
            for j in range(10): B[i][j] += x[i] * y[j]
    for i in range(10):
        A[i][i] += keep * len(X)
    M = [a + b for a, b in zip(A, B)]
    for c in range(n):
        p = max(range(c, n), key=lambda r: abs(M[r][c]))
        M[c], M[p] = M[p], M[c]
        M[c] = [x / M[c][c] for x in M[c]]
        for r in range(n):
            if r != c:
                M[r] = [a - M[r][c] * b for a, b in zip(M[r], M[c])]
    return [[x / size[i] for x in M[i][n:]] for i in range(n)]


def correction(W, target, u):
    x = [clip(target[1 + i] - u[1 + i], 12) for i in range(10)] + [1.0]
    return [clip(sum(a * w[j] for a, w in zip(x, W)), 6) for j in range(10)]


def learn(rows):
    model, styles = recogniser(rows), typical(rows)
    return model, styles, corrector(rows, model, styles)


def check(job):
    rows, fold, k = job
    model, styles, W = learn([r for r in rows if fold[r[1]] != k])
    rng, out = random.Random(k), []
    for s, artist, v in rows:
        if fold[artist] != k:
            continue
        away = []
        for size in (0, 1, 2, 3):
            u = unfinished(v, rng, size, False)
            c = correction(W, blend(styles, chances(model, u)), u)
            d = [u[1 + i] + c[i] - v[1 + i] for i in range(10)]
            m = sum(d[2:8]) / 6
            away.append((st.fmean(abs(u[1 + i] - v[1 + i]) for i in range(1, 9)), st.fmean(abs(x - m) for x in d[1:9])))
        out.append((s, chances(model, v), away))
    return out


def main(songs, music, header):
    rows = read(songs, music)
    artists = sorted({r[1] for r in rows})
    random.Random(4).shuffle(artists)
    fold = {a: i % FOLDS for i, a in enumerate(artists)}
    with Pool(FOLDS) as pool:
        res = [x for part in pool.map(check, [(rows, fold, k) for k in range(FOLDS)]) for x in part]
    right = lambda n: 100 * st.fmean(st.fmean(s in sorted(range(7), key=lambda i: -p[i])[:n] for s, p, _ in res if s == c) for c in range(7))
    print(f"{len(rows)} songs, artists it has not heard: style found {right(1):.0f} %, among its first two {right(2):.0f} %")
    for i, name in enumerate(("no", "a mild", "a clear", "a strong")):
        print(f"  {name} fault: {st.fmean(r[2][i][0] for r in res):.2f} dB away, then {st.fmean(r[2][i][1] for r in res):.2f} dB, worse in {100 * st.fmean(r[2][i][1] > r[2][i][0] for r in res):.0f} %")
    if header == "--check":
        return

    model, styles, W = learn(rows)
    row = lambda v: "{ " + ", ".join(f"{x:.4f}f" for x in v) + " }"
    table = lambda rows_: "{\n        " + ",\n        ".join(map(row, rows_)) + " }"
    mean, spread, weights = model
    with open(header, "w", encoding="utf8", newline="\n") as f:
        f.write(f"""#pragma once
// Made by Tools/Mastering/train_styles.py from {len(rows)} songs; do not edit.
// The styles are {", ".join(STYLES)}.
namespace Devices::Master::Model
{{
    constexpr int kKnown = {len(STYLES)}, kHeard = {len(mean)};

    /** The middle song of each style. */
    inline constexpr float lufs[kKnown] = {row(s[0][0] for s in styles)};
    inline constexpr float tone[kKnown][10] = {table(s[0][TONE] for s in styles)};
    inline constexpr float width[kKnown][4] = {table(s[0][WIDTH] for s in styles)};
    inline constexpr float punch[kKnown][4] = {table(s[0][PUNCH] for s in styles)};
    /** Half the range that the middle half of the songs covers. */
    inline constexpr float spread[kKnown][10] = {table(s[1][TONE] for s in styles)};

    /** Recognising a style: tone, width and traits, against their mean and spread. */
    inline constexpr float mean[kHeard] = {row(mean)};
    inline constexpr float scale[kHeard] = {row(spread)};
    inline constexpr float weights[kKnown][kHeard + 1] = {table(weights)};

    /** From the distance to the style, octave by octave and a 1, to the tone correction. */
    inline constexpr float correct[11][10] = {table(W)};
}}
""")
    print("wrote", header)


if __name__ == "__main__":
    main(*sys.argv[1:4])
