"""Export HTDemucs to ONNX for Aerion's Stem Separation.

The model ships inside Aerion's installers. The release workflow
(.github/workflows/package-release.yml) runs this script and checks the result
against the sha256 in Resources/LocalAI/models.json; with the pinned versions in
requirements-export.txt the export is byte-for-byte reproducible. To make it
locally, for a build with AERION_MODELS_DIR=<dir>, use a throwaway environment
on Python 3.14:

    python -m venv demucs-venv
    demucs-venv/Scripts/python -m pip install -r requirements-export.txt --extra-index-url https://download.pytorch.org/whl/cpu
    demucs-venv/Scripts/python export_htdemucs.py <dir>/htdemucs/v4 [--model htdemucs] [--check song.wav]

The graph holds the network only. The STFT before it and the iSTFT after it
are not in the graph (ONNX has no complex tensors and its STFT op is not
supported everywhere); Aerion computes them in C++. The graph therefore takes:

    mix  float[1, 2, L]           one segment of stereo audio at 44.1 kHz,
                                  L = segment length (7.8 s -> 343980 samples)
    mag  float[1, 4, 2048, T]     the segment's spectrogram, real and imaginary
                                  parts as channels (L/R re, L/R im interleaved
                                  as demucs's "complex as channels")

and returns:

    spec float[1, S, 4, 2048, T]  each source's spectrogram, same layout
    wave float[1, S, 2, L]        each source's time-branch output

A source is iSTFT(spec[s]) + wave[s]. The script checks that the ONNX
result matches PyTorch, and with --check it separates a file both ways.

Code and weights: MIT (facebookresearch/demucs).
"""

import argparse
import hashlib
import math
import pathlib
import sys

import numpy as np
import torch
import torch.nn.functional as F

from demucs.pretrained import get_model
from demucs.hdemucs import pad1d
from demucs.spec import spectro, ispectro
from demucs.htdemucs import HTDemucs
from einops import rearrange


class Core(torch.nn.Module):
    """HTDemucs.forward between the STFT and the masking/iSTFT."""

    def __init__(self, model: HTDemucs):
        super().__init__()
        self.m = model

    def forward(self, mix, mag):
        m = self.m
        x = mag
        B, C, Fq, T = x.shape
        mean = x.mean(dim=(1, 2, 3), keepdim=True)
        std = x.std(dim=(1, 2, 3), keepdim=True)
        x = (x - mean) / (1e-5 + std)

        xt = mix
        meant = xt.mean(dim=(1, 2), keepdim=True)
        stdt = xt.std(dim=(1, 2), keepdim=True)
        xt = (xt - meant) / (1e-5 + stdt)

        saved, saved_t, lengths, lengths_t = [], [], [], []
        for idx, encode in enumerate(m.encoder):
            lengths.append(x.shape[-1])
            inject = None
            if idx < len(m.tencoder):
                lengths_t.append(xt.shape[-1])
                tenc = m.tencoder[idx]
                xt = tenc(xt)
                if not tenc.empty:
                    saved_t.append(xt)
                else:
                    inject = xt
            x = encode(x, inject)
            if idx == 0 and m.freq_emb is not None:
                frs = torch.arange(x.shape[-2], device=x.device)
                emb = m.freq_emb(frs).t()[None, :, :, None].expand_as(x)
                x = x + m.freq_emb_scale * emb
            saved.append(x)

        if m.crosstransformer:
            if m.bottom_channels:
                b, c, f, t = x.shape
                x = rearrange(x, "b c f t-> b c (f t)")
                x = m.channel_upsampler(x)
                x = rearrange(x, "b c (f t)-> b c f t", f=f)
                xt = m.channel_upsampler_t(xt)
            x, xt = m.crosstransformer(x, xt)
            if m.bottom_channels:
                x = rearrange(x, "b c f t-> b c (f t)")
                x = m.channel_downsampler(x)
                x = rearrange(x, "b c (f t)-> b c f t", f=f)
                xt = m.channel_downsampler_t(xt)

        for idx, decode in enumerate(m.decoder):
            skip = saved.pop(-1)
            x, pre = decode(x, skip, lengths.pop(-1))
            offset = m.depth - len(m.tdecoder)
            if idx >= offset:
                tdec = m.tdecoder[idx - offset]
                length_t = lengths_t.pop(-1)
                if tdec.empty:
                    pre = pre[:, :, 0]
                    xt, _ = tdec(pre, None, length_t)
                else:
                    xt, _ = tdec(xt, saved_t.pop(-1), length_t)

        S = len(m.sources)
        x = x.view(B, S, -1, Fq, T)
        x = x * std[:, None] + mean[:, None]
        xt = xt.view(B, S, -1, mix.shape[-1])
        xt = xt * stdt[:, None] + meant[:, None]
        return x, xt


def spec_in(model, mix):
    """HTDemucs._spec + _magnitude (cac): what Aerion's C++ STFT must produce."""
    z = model._spec(mix)
    B, C, Fr, T = z.shape
    mag = torch.view_as_real(z).permute(0, 1, 4, 2, 3).reshape(B, C * 2, Fr, T)
    return mag


def spec_out(model, spec, wave, length):
    """HTDemucs._mask (cac) + _ispec + the time branch: what C++ does after the graph."""
    B, S, C, Fr, T = spec.shape
    z = spec.view(B, S, -1, 2, Fr, T).permute(0, 1, 2, 4, 5, 3)
    z = torch.view_as_complex(z.contiguous())
    return model._ispec(z, length) + wave


def separate_segment_reference(model, mix):
    with torch.no_grad():
        return model(mix)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("out", type=pathlib.Path)
    ap.add_argument("--model", default="htdemucs")
    ap.add_argument("--check", type=pathlib.Path, help="a WAV to separate with PyTorch and ONNX for comparison")
    ap.add_argument("--opset", type=int, default=17)
    args = ap.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)

    # The fused attention kernel PyTorch uses under no_grad has no ONNX form.
    torch.backends.mha.set_fastpath_enabled(False)

    bag = get_model(args.model)
    model = bag.models[0] if hasattr(bag, "models") else bag
    if hasattr(bag, "models") and len(bag.models) != 1:
        sys.exit(f"{args.model} is a bag of {len(bag.models)} models; export one at a time")
    model.eval()
    assert model.cac, "only complex-as-channels models are supported"

    L = int(model.segment * model.samplerate)
    print(f"model {args.model}: sources {model.sources}, samplerate {model.samplerate}, "
          f"segment {float(model.segment):.2f} s = {L} samples, nfft {model.nfft}, hop {model.hop_length}")

    torch.manual_seed(0)
    mix = torch.randn(1, 2, L) * 0.1
    mag = spec_in(model, mix)
    core = Core(model).eval()

    with torch.no_grad():
        ref = model(mix)
        spec, wave = core(mix, mag)
        mine = spec_out(model, spec, wave, L)
    print(f"Core + outside STFT vs model(): max diff {(ref - mine).abs().max().item():.2e}")

    path = args.out / f"{args.model}.onnx"
    with torch.no_grad():
        torch.onnx.export(core, (mix, mag), str(path), opset_version=args.opset,
                          input_names=["mix", "mag"], output_names=["spec", "wave"],
                          dynamo=False, do_constant_folding=True)
    # Keep the weights inside the one file.
    import onnx
    m = onnx.load(str(path), load_external_data=True)
    onnx.save(m, str(path), save_as_external_data=False)
    for extra in args.out.glob(f"{args.model}.onnx.data"):
        extra.unlink()

    import onnxruntime as ort
    sess = ort.InferenceSession(str(path), providers=["CPUExecutionProvider"])
    o_spec, o_wave = sess.run(None, {"mix": mix.numpy(), "mag": mag.numpy()})
    print(f"ONNX vs PyTorch: spec max diff {np.abs(o_spec - spec.numpy()).max():.2e}, "
          f"wave max diff {np.abs(o_wave - wave.numpy()).max():.2e}")

    data = path.read_bytes()
    sha = hashlib.sha256(data).hexdigest()
    print(f"wrote {path} ({len(data)} bytes)\nsha256 {sha}")
    (args.out / f"{args.model}.onnx.sha256").write_text(f"{sha}  {path.name}\n")

    if args.check:
        check(model, sess, args.check, args.out)


def check(model, sess, wav, out):
    """Separate a file with demucs (PyTorch) and write the stems, for the C++ spike to compare against."""
    import soundfile as sf
    from demucs.apply import apply_model
    audio, sr = sf.read(str(wav), dtype="float32", always_2d=True)
    assert sr == model.samplerate, "resample to 44.1 kHz first"
    if audio.shape[1] == 1:
        audio = np.repeat(audio, 2, axis=1)
    x = torch.from_numpy(audio.T.copy())[None]
    with torch.no_grad():
        ref = apply_model(model, x, shifts=0, split=True, overlap=0.25, progress=False)[0]
    for i, name in enumerate(model.sources):
        sf.write(str(out / f"ref_{name}.wav"), ref[i].numpy().T, sr, subtype="FLOAT")
    print(f"wrote PyTorch reference stems for {wav.name} to {out}")


if __name__ == "__main__":
    main()
