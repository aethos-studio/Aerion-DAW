"""Export EfficientAT (mn10_as) to ONNX for Aerion's Break Down Song.

EfficientAT names what sounds in a recording: 527 kinds of sound of Google's
AudioSet, most instruments among them. Florian Schmid, Khaled Koutini and
Gerhard Widmer, Johannes Kepler University Linz. Code and weights: MIT
(github.com/fschmid56/EfficientAT).

    demucs-venv/bin/python export_instruments.py <dir>/efficientat/mn10_as

Same pinned environment as export_htdemucs.py (requirements-export.txt); with it
the result is byte for byte the one in Resources/LocalAI/models.json.

The graph takes sound itself, so Aerion needs no spectrogram code of its own:
    in   "audio"   [batch, samples]   mono, 32 kHz, -1..1; 10 s is what it was trained on
    out  "scores"  [batch, 527]       0..1 for each AudioSet class, each on its own
"""
import argparse
import hashlib
import pathlib
import sys
import urllib.request

import numpy as np
import torch
from torch import nn

WEIGHTS = "https://github.com/fschmid56/EfficientAT/releases/download/v0.0.1/mn10_as_mAP_471.pt"
WEIGHTS_SHA256 = "0bd7dc2443af498c289a2e739f02ebb515d6aa3fd3ab9db539c86123ae368a4e"
RATE, WINDOW, FFT, HOP, MELS = 32000, 800, 1024, 320, 128


class Spectrogram(nn.Module):
    """The log mel spectrogram EfficientAT was trained on (its AugmentMelSTFT in
    eval mode), with the Fourier transform written as a convolution."""

    def __init__(self):
        super().__init__()
        from torchaudio.compliance.kaldi import get_mel_banks
        pad = (FFT - WINDOW) // 2
        window = np.pad(np.hanning(WINDOW), (pad, pad))
        phase = 2.0 * np.pi * np.outer(np.arange(FFT // 2 + 1), np.arange(FFT)) / FFT
        kernels = np.concatenate([np.cos(phase) * window, -np.sin(phase) * window])
        self.register_buffer("kernels", torch.tensor(kernels[:, None, :], dtype=torch.float32))
        self.register_buffer("preemphasis", torch.tensor([[[-0.97, 1.0]]]))
        mel, _ = get_mel_banks(MELS, FFT, RATE, 0.0, RATE / 2 - 1000.0, vtln_low=100.0, vtln_high=-500.0, vtln_warp_factor=1.0)
        self.register_buffer("mel", nn.functional.pad(mel, (0, 1)).float())

    def forward(self, x):
        x = nn.functional.conv1d(x.unsqueeze(1), self.preemphasis)
        x = nn.functional.pad(x, (FFT // 2, FFT // 2), mode="reflect")
        x = nn.functional.conv1d(x, self.kernels, stride=HOP) ** 2
        power = x[:, :FFT // 2 + 1] + x[:, FFT // 2 + 1:]
        return ((torch.matmul(self.mel, power) + 0.00001).log() + 4.5) / 5.0


# MobileNetV3 as EfficientAT builds it, with its names, so that its weights load.
def conv(inputs, outputs, kernel=1, stride=1, groups=1, activation=None):
    layers = [nn.Conv2d(inputs, outputs, kernel, stride, (kernel - 1) // 2, groups=groups, bias=False),
              nn.BatchNorm2d(outputs, eps=0.001)]
    return nn.Sequential(*layers, *([activation()] if activation else []))


class SqueezeFrequency(nn.Module):
    """Squeeze-and-excitation over the channels, in the wrapper the weights name."""

    class Layer(nn.Module):
        def __init__(self, channels, squeezed):
            super().__init__()
            self.fc1, self.fc2 = nn.Linear(channels, squeezed), nn.Linear(squeezed, channels)

        def forward(self, x):
            scale = torch.sigmoid(self.fc2(torch.relu(self.fc1(x.mean((2, 3))))))
            return x * scale[:, :, None, None]

    def __init__(self, channels, squeezed):
        super().__init__()
        self.conc_se_layers = nn.ModuleList([self.Layer(channels, squeezed)])

    def forward(self, x):
        return self.conc_se_layers[0](x)


class Block(nn.Module):
    def __init__(self, inputs, kernel, expanded, outputs, squeezed, activation, stride):
        super().__init__()
        layers = [conv(inputs, expanded, activation=activation)] if expanded != inputs else []
        layers.append(conv(expanded, expanded, kernel, stride, expanded, activation))
        if squeezed:
            layers.append(SqueezeFrequency(expanded, squeezed))
        layers.append(conv(expanded, outputs))
        self.block = nn.Sequential(*layers)
        self.residual = stride == 1 and inputs == outputs

    def forward(self, x):
        return self.block(x) + x if self.residual else self.block(x)


class Tagger(nn.Module):
    def __init__(self):
        super().__init__()
        R, H = nn.ReLU, nn.Hardswish
        self.features = nn.Sequential(
            conv(1, 16, 3, 2, activation=H),
            Block(16, 3, 16, 16, 0, R, 1),
            Block(16, 3, 64, 24, 0, R, 2), Block(24, 3, 72, 24, 0, R, 1),
            Block(24, 5, 72, 40, 24, R, 2), Block(40, 5, 120, 40, 32, R, 1), Block(40, 5, 120, 40, 32, R, 1),
            Block(40, 3, 240, 80, 0, H, 2), Block(80, 3, 200, 80, 0, H, 1),
            Block(80, 3, 184, 80, 0, H, 1), Block(80, 3, 184, 80, 0, H, 1),
            Block(80, 3, 480, 112, 120, H, 1), Block(112, 3, 672, 112, 168, H, 1),
            Block(112, 5, 672, 160, 168, H, 2), Block(160, 5, 960, 160, 240, H, 1), Block(160, 5, 960, 160, 240, H, 1),
            conv(160, 960, activation=H))
        self.classifier = nn.Sequential(nn.AdaptiveAvgPool2d(1), nn.Flatten(1), nn.Linear(960, 1280), H(), nn.Identity(), nn.Linear(1280, 527))
        self.spectrogram = Spectrogram()

    def forward(self, audio):
        return torch.sigmoid(self.classifier(self.features(self.spectrogram(audio).unsqueeze(1))))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("out", type=pathlib.Path)
    args = ap.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)

    data = urllib.request.urlopen(WEIGHTS, timeout=60).read()
    if hashlib.sha256(data).hexdigest() != WEIGHTS_SHA256:
        sys.exit("the published weights have changed")
    weights = args.out / "weights.pt"
    weights.write_bytes(data)
    state = torch.load(weights, map_location="cpu", weights_only=True)
    weights.unlink()

    model = Tagger().eval()
    missing, unexpected = model.load_state_dict(state, strict=False)
    if unexpected or any(not m.startswith("spectrogram.") for m in missing):
        sys.exit(f"the weights do not fit: {missing} {unexpected}")

    torch.manual_seed(0)
    audio = torch.randn(2, RATE * 10) * 0.1
    path = args.out / "instruments.onnx"
    with torch.no_grad():
        reference = model(audio)
        torch.onnx.export(model, (audio,), str(path), opset_version=17, input_names=["audio"], output_names=["scores"],
                          dynamic_axes={"audio": {0: "batch", 1: "samples"}, "scores": {0: "batch"}},
                          dynamo=False, do_constant_folding=True)

    import onnxruntime as ort
    scores = ort.InferenceSession(str(path), providers=["CPUExecutionProvider"]).run(None, {"audio": audio.numpy()})[0]
    print(f"ONNX vs PyTorch: max diff {np.abs(scores - reference.numpy()).max():.2e}")
    data = path.read_bytes()
    print(f"wrote {path} ({len(data)} bytes)\nsha256 {hashlib.sha256(data).hexdigest()}")


if __name__ == "__main__":
    main()
