"""rave_gif.py — the README's animation: every scene in turn, a few seconds each, as the panel shows them. Runs the
simulator (rave_sim.py) on its test track, away from the drops (no strobing). The LEDs are redrawn 5 px apart, not the
panel's 7, to keep the file small.

  python3 tools/rave_gif.py [--out scenes.gif] [--secs 1.6] [--fps 20]

Needs numpy and Pillow.
"""
import argparse
import os
import subprocess
import tempfile
from concurrent.futures import ThreadPoolExecutor

import numpy as np
from PIL import Image, ImageDraw, ImageFont

import rave_sim

# The show's order, and where in the test track each one is shown from (s)
SCENES = [("cross", 21.4), ("dna", 22), ("ecg", 26), ("pills", 22), ("caduceus", 21.4), ("marquee", 13), ("heart", 22),
          ("kaleido", 22), ("vitals", 24), ("molecules", 24), ("xray", 22)]

LG, PITCH = 66, 5
DOT = np.array([[.45, 1, 1, .45], [1, 1, 1, 1], [1, 1, 1, 1], [.45, 1, 1, .45]])


def small(path):
    """The simulator's frame (466 x 466, an LED's middle at 5 + 7 i), its LEDs PITCH px apart"""
    y, x = np.mgrid[0:LG, 0:LG]
    led = np.fromfile(path, np.uint8).reshape(466, 466, 3)[5 + y * 7, 5 + x * 7]
    im = np.zeros((LG, PITCH, LG, PITCH, 3))
    im[:, :4, :, :4] = led[:, None, :, None] * DOT[None, :, None, :, None]
    return Image.fromarray(im.reshape(LG * PITCH, LG * PITCH, 3).astype(np.uint8))


def captioned(im, name, font):
    """In 120 colors of its own + 8 fixed greys for the name: white in every frame, whatever the scene's colors are"""
    text = Image.new("L", im.size)
    ImageDraw.Draw(text).text((6, 311), name, fill=255, font=font)
    t = np.asarray(text).astype(int)
    q = im.quantize(120, dither=Image.Dither.NONE)
    pal = (q.getpalette() + [0] * 360)[:360] + [g * 255 // 7 for g in range(8) for _ in range(3)]
    out = Image.fromarray(np.where(t > 0, 120 + t * 7 // 255, np.asarray(q)).astype(np.uint8), "P")
    out.putpalette(pal)
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=os.path.join(rave_sim.ROOT, "scenes.gif"))
    ap.add_argument("--secs", type=float, default=1.6)
    ap.add_argument("--fps", type=int, default=20)
    a = ap.parse_args()
    wav = os.path.join(rave_sim.ROOT, "build", "rave", "track.wav")
    if not os.path.exists(wav):
        rave_sim.make_track(wav)
    exe = rave_sim.build(None)
    n = round(a.secs * a.fps)
    font = ImageFont.load_default(13)

    def scene(s):
        name, t0 = s
        with tempfile.TemporaryDirectory() as d:
            subprocess.run([exe, wav, d, "--scene", name, "--from", str(t0), "--to", str(t0 + (n - 1) / a.fps), "--count",
                            str(n)], check=True, stdout=subprocess.DEVNULL)
            out = []
            for line in open(os.path.join(d, "index.txt")):
                out.append(captioned(small(os.path.join(d, line.split()[0])), name, font))
            return out

    with ThreadPoolExecutor(4) as ex:
        frames = [f for fs in ex.map(scene, SCENES) for f in fs]
    frames[0].save(a.out, save_all=True, append_images=frames[1:], duration=1000 // a.fps, loop=0, optimize=False)
    print(f"{a.out}: {len(frames)} frames, {os.path.getsize(a.out) / 1e6:.1f} MB")


if __name__ == "__main__":
    main()
