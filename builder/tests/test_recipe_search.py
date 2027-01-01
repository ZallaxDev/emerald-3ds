"""gen_recipe's table of the ROM's 8-byte windows only saves searches: what it
rules out is nowhere in the ROM, and the recipe is the one a plain search makes."""
import random
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
import gen_recipe  # noqa: E402


class PlainCover(gen_recipe.Cover):
    def may_hold(self, window):
        return True


class RecipeSearchTest(unittest.TestCase):
    def setUp(self):
        rng = random.Random(62)
        self.rom = bytes(rng.randrange(256) for _ in range(4099)) + bytes(64) + b"\xff" * 64
        parts = []
        for _ in range(200):
            at, size = rng.randrange(len(self.rom)), rng.randrange(1, 90)
            parts.append(self.rom[at:at + size])
            parts.append(bytes(rng.randrange(256) for _ in range(rng.randrange(40))))
        self.data = b"".join(parts)

    def test_every_window_of_the_rom_is_found(self):
        cover = gen_recipe.Cover(self.rom)
        for at in range(len(self.rom) - 7):
            self.assertTrue(cover.may_hold(self.rom[at:at + 8]), at)

    def test_what_is_not_there_is_ruled_out(self):
        cover = gen_recipe.Cover(self.rom)
        rng = random.Random(63)
        held = sum(cover.may_hold(bytes(rng.randrange(256) for _ in range(8))) for _ in range(1000))
        self.assertLess(held, 10)

    def test_same_recipe_as_a_plain_search(self):
        fast, plain = gen_recipe.Cover(self.rom), PlainCover(self.rom)
        self.assertEqual(fast.run(self.data, None), plain.run(self.data, None))
        self.assertEqual(fast.literals, plain.literals)
        self.assertGreater(len(fast.literals), 0)


if __name__ == "__main__":
    unittest.main()
