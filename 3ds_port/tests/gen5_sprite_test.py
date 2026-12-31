"""Synthetic converter + native parser/renderer state test without the SDK."""
import importlib.util
from pathlib import Path
import subprocess
import tempfile

from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("convert_gen5", ROOT / "scripts/convert_gen5_sprite.py")
converter = importlib.util.module_from_spec(spec)
spec.loader.exec_module(converter)


def main():
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        gif = root / "synthetic.gif"
        a = Image.new("RGBA", (128, 128), (255, 0, 0, 255))
        b = Image.new("RGBA", (128, 128), (0, 255, 0, 255))
        a.save(gif, save_all=True, append_images=[b], duration=[100, 200], loop=0)
        target = root / "gen5" / "001-front-normal-0.g5s"
        converter.convert(gif, target)
        data = target.read_bytes()
        (root / "bad-truncated.g5s").write_bytes(data[:-1])
        (root / "bad-delay.g5s").write_bytes(data[:16] + b"\0\0" + data[18:])
        (root / "bad-palette.g5s").write_bytes(data[:18] + b"\1\0" + data[20:])
        tampered = bytearray(data)
        tampered[800] ^= 1
        (root / "bad-crc.g5s").write_bytes(tampered)
        exe = root / "gen5-test"
        subprocess.run(["gcc", "-std=c11", "-Wall", "-Wextra", "-Werror",
                        "-I" + str(ROOT / "tests/gen5_host"), "-I" + str(ROOT / "include"),
                        str(ROOT / "tests/gen5_sprite_test.c"),
                        str(ROOT / "src/3ds_gen5.c"), str(ROOT / "src/3ds_gen5_pack.c"),
                        "-o", str(exe)], check=True)
        subprocess.run([str(exe)], cwd=root, check=True)
        game = root / "gen5-game-test"
        subprocess.run(["gcc", "-std=c11", "-Wall", "-Wextra", "-Werror",
                        "-I" + str(ROOT / "tests/gen5_host"), "-I" + str(ROOT / "include"),
                        str(ROOT / "tests/gen5_game_test.c"),
                        str(ROOT / "src/3ds_gen5_game.c"), "-o", str(game)], check=True)
        subprocess.run([str(game)], check=True)
        print("Game-side OAM identity and fallback gates passed")


if __name__ == "__main__":
    main()
