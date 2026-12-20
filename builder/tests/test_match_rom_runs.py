"""match_rom.Matcher.bracketed_runs: strings between two placed neighbours that
the other ROM's chain joins exactly take the chain's strings. Synthetic bytes
only: nothing of either ROM."""
import sys
import unittest
from collections import defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "locale_research"))
import match_rom  # noqa: E402


def matcher(jp, runs, placed):
    """A Matcher with only what bracketed_runs reads: the other ROM's bytes,
    the runs of adjacent EN strings and the placements so far."""
    m = match_rom.Matcher.__new__(match_rom.Matcher)
    m.jp = jp
    m.placed = dict(placed)
    m.how = {}
    m.votes = defaultdict(dict)
    m.text_runs = lambda: runs
    return m


def run_of(*offsets):
    # (EN start, end, next) per string; odd starts, so no word alignment applies
    return [(o, o + 5, o + 10) for o in offsets]


class BracketedRunsTests(unittest.TestCase):
    def setUp(self):
        # another menu's four labels at 0, then the run itself at 40:
        # L1 L2 | M1 M2 M3 M4 | X, X a copy of the string at 30
        self.jp = (b"t1\xfft2\xfft3\xfft4\xff" + bytes(18)        # 0..29
                   + b"xx\xff" + bytes(7)                         # 30..39
                   + b"l1\xffl2\xffm1\xffm2\xffm3\xffm4\xffxx\xffnext\xff")
        self.run = run_of(1, 11, 21, 31, 41, 51, 61, 71)
        self.offsets = {"l1": 40, "l2": 43, "m1": 46, "m2": 49, "m3": 52, "m4": 55, "xx": 58,
                        "next": 61}

    def test_misplaced_run_takes_the_chain(self):
        o = self.offsets
        placed = {1: o["l1"], 11: o["l2"], 21: 0, 31: 3, 41: 6, 51: 9, 61: 30, 71: o["next"]}
        m = matcher(self.jp, [self.run], placed)
        self.assertEqual(m.bracketed_runs(), 4)
        self.assertEqual([m.placed[e] for e in (21, 31, 41, 51)],
                         [o["m1"], o["m2"], o["m3"], o["m4"]])
        self.assertEqual({m.how[e] for e in (21, 31, 41, 51)}, {"bracket"})

    def test_a_copy_elsewhere_is_kept(self):
        o = self.offsets
        placed = {1: o["l1"], 11: o["l2"], 21: 0, 31: 3, 41: 6, 51: 9, 61: 30, 71: o["next"]}
        m = matcher(self.jp, [self.run], placed)
        m.bracketed_runs()
        # "xx" at 30 holds the same bytes as the chain's "xx" at 58: left alone
        self.assertEqual(m.placed[61], 30)
        self.assertNotIn(61, m.how)

    def test_nothing_without_a_landing(self):
        o = self.offsets
        # the string after the stretch is placed off the chain: nothing to join
        placed = {1: o["l1"], 11: o["l2"], 21: 0, 31: 3, 41: 6, 51: 9, 61: 30, 71: 12}
        m = matcher(self.jp, [self.run], placed)
        self.assertEqual(m.bracketed_runs(), 0)
        self.assertEqual(m.placed, placed)

    def test_a_consistent_run_is_unchanged(self):
        o = self.offsets
        placed = {1: o["l1"], 11: o["l2"], 21: o["m1"], 31: o["m2"], 41: o["m3"], 51: o["m4"],
                  61: o["xx"], 71: o["next"]}
        m = matcher(self.jp, [self.run], placed)
        self.assertEqual(m.bracketed_runs(), 0)
        self.assertEqual(m.placed, placed)

    def test_skipped_runs_are_left_alone(self):
        o = self.offsets
        placed = {1: o["l1"], 11: o["l2"], 21: 0, 31: 3, 41: 6, 51: 9, 61: 30, 71: o["next"]}
        m = matcher(self.jp, [self.run], placed)
        self.assertEqual(m.bracketed_runs(skip={21}), 0)


if __name__ == "__main__":
    unittest.main()
