"""Convert a locally supplied animated GIF/PNG to a bounded G5SP pack.

No downloads, ROM reading, game data, or copyrighted artwork are bundled.
Outputs are kept outside the game data pack on the player's SD card.
"""
import argparse
import os
from pathlib import Path
import struct
import tempfile
import zlib

from PIL import Image, ImageSequence

DIM = 128
MAX_FRAMES = 64


def convert(source: Path, destination: Path, baseline_pad: int = 0) -> None:
    if not 0 <= baseline_pad < DIM:
        raise ValueError("baseline padding must be 0..127")
    frames = []
    with Image.open(source) as original:
        if original.format not in {"GIF", "PNG"}:
            raise ValueError("Expected a local GIF or PNG")
        if original.width > 1024 or original.height > 1024:
            raise ValueError("Sprite canvas exceeds 1024×1024")
        if original.n_frames > MAX_FRAMES:
            raise ValueError("Sprite has more than 64 frames")
        # One scale and baseline for the complete animation, not per frame.
        scale = min(1, DIM / original.width, (DIM - baseline_pad) / original.height)
        size = (max(1, round(original.width * scale)), max(1, round(original.height * scale)))
        for frame in ImageSequence.Iterator(original):
            rgba = frame.convert("RGBA").resize(size, Image.Resampling.NEAREST)
            canvas = Image.new("RGBA", (DIM, DIM))
            canvas.paste(rgba, ((DIM - size[0]) // 2, DIM - baseline_pad - size[1]))
            rgb = canvas.convert("RGB")
            quantized = rgb.quantize(colors=255, method=Image.Quantize.MEDIANCUT,
                                     dither=Image.Dither.NONE)
            colors = quantized.getpalette()
            palette = [0]
            for i in range(255):
                r, g, b = colors[3*i:3*i+3] if len(colors) >= 3*i+3 else (0, 0, 0)
                palette.append(((r >> 3) << 11) | ((g >> 3) << 6) | ((b >> 3) << 1) | 1)
            indices = bytes(0 if a < 128 else ix + 1
                            for a, ix in zip(canvas.getchannel("A").tobytes(), quantized.tobytes()))
            if not any(indices):
                raise ValueError("Entirely transparent sprite frame")
            # Frame delay in emulated 60 Hz game frames.
            ticks = max(1, min(600, round(frame.info.get("duration", 100) * 60 / 1000)))
            record = struct.pack("<H256H", ticks, *palette) + indices
            frames.append(record + struct.pack("<I", zlib.crc32(record)))
    if not 1 <= len(frames) <= MAX_FRAMES:
        raise ValueError("Expected 1..64 frames")
    destination.parent.mkdir(parents=True, exist_ok=True)
    temporary = None
    try:
        with tempfile.NamedTemporaryFile(dir=destination.parent, prefix=".g5sp-", delete=False) as f:
            temporary = Path(f.name)
            f.write(struct.pack("<4s6H", b"G5SP", 1, DIM, DIM, len(frames), 0, 0))
            for frame in frames:
                f.write(frame)
            f.flush()
            os.fsync(f.fileno())
        os.replace(temporary, destination)
    finally:
        if temporary is not None:
            temporary.unlink(missing_ok=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("input", type=Path)
    parser.add_argument("output_dir", type=Path, help="gen5 directory on SD or in a local staging folder")
    parser.add_argument("--species", type=int, required=True, choices=range(1, 387), metavar="1..386")
    parser.add_argument("--side", choices=("front", "back"), required=True)
    parser.add_argument("--shiny", action="store_true")
    parser.add_argument("--form", type=int, default=0, choices=range(0, 28), metavar="0..27")
    parser.add_argument("--baseline-pad", type=int, default=0)
    args = parser.parse_args()
    filename = f"{args.species:03d}-{args.side}-{'shiny' if args.shiny else 'normal'}-{args.form}.g5s"
    convert(args.input, args.output_dir / filename, args.baseline_pad)
    print(args.output_dir / filename)


if __name__ == "__main__":
    main()
