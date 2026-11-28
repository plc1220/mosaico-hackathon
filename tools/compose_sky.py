"""Compose each wallpaper’s four sky visitors for one GSP animation player.

Run `python3 tools/compose_sky.py` from the Windowsill project with Pillow installed.
"""
from bisect import bisect_right
from dataclasses import dataclass
from itertools import accumulate
from math import lcm
from pathlib import Path

from PIL import Image


IMAGE_DIR = Path(__file__).resolve().parents[1] / "components/app_hello/ui/images"
ORIGIN = (343, 7)
SIZE = (87, 298)
POSITIONS = {"beam": (343, 7), "cage": (386, 109), "flight": (352, 231), "visitor": (396, 275)}


@dataclass
class Layer:
    xy: tuple[int, int]
    frames: list[Image.Image]
    ends: list[int]

    def at(self, time_ms: int) -> Image.Image:
        return self.frames[bisect_right(self.ends, time_ms % self.ends[-1])]


def load_layers(theme: str) -> list[Layer]:
    layers = []
    for name, (x, y) in POSITIONS.items():
        prefix = f"{theme}-" if theme == "dusk" or name == "visitor" else ""
        frames, durations = [], []
        with Image.open(IMAGE_DIR / f"{prefix}{name}.gif") as src:
            for index in range(src.n_frames):
                src.seek(index)
                frames.append(src.convert("RGBA"))
                durations.append(src.info["duration"])
        layers.append(Layer((x - ORIGIN[0], y - ORIGIN[1]), frames, list(accumulate(durations))))
    return layers


def compose(theme: str) -> None:
    layers = load_layers(theme)
    period = lcm(*(layer.ends[-1] for layer in layers))
    boundaries = {0, period}
    for layer in layers:
        for start in range(0, period, layer.ends[-1]):
            boundaries.update(start + end for end in layer.ends)
    times = sorted(boundaries)

    # A shared, exact palette keeps every original colour, reserving index zero for alpha.
    palette_colors = sorted({
        color[:3] for layer in layers for frame in layer.frames
        for _, color in frame.getcolors(256) if color[3]
    })
    if len(palette_colors) > 255:
        raise ValueError("Combined artwork exceeds the GIF palette")
    entries = {(*rgb, 255): i + 1 for i, rgb in enumerate(palette_colors)}
    palette = bytes(channel for rgb in [(0, 0, 0), *palette_colors] for channel in rgb)
    for layer in layers:
        for index, frame in enumerate(layer.frames):
            indexed = Image.new("P", frame.size)
            indexed.putpalette(palette)
            pixels = frame.load()
            indexed.putdata([entries.get(pixels[x, y], 0)
                             for y in range(frame.height) for x in range(frame.width)])
            indexed.info["transparency"] = 0
            layer.frames[index] = indexed

    frames = []
    for start in times[:-1]:
        frame = Image.new("P", SIZE, 0)
        frame.putpalette(palette)
        for layer in layers:
            frame.paste(layer.at(start), layer.xy)
        frames.append(frame)
    out = IMAGE_DIR / f"{theme}-sky.gif"
    durations = [end - start for start, end in zip(times, times[1:])]
    frames[0].save(out, save_all=True, append_images=frames[1:], duration=durations,
                   loop=0, disposal=2, background=0, transparency=0, optimize=False)
    print(f"{out.name}: {len(frames)} poses, {period} ms, {len(entries)} colors, {out.stat().st_size:,} bytes")


if __name__ == "__main__":
    for theme_name in ("day", "dusk"):
        compose(theme_name)
