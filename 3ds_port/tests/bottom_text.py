"""src/3ds_bottom_ui.c as the compiler reads it, for the tests that take code from
its text: the file with its 3ds_bottom_*.inc pieces in place of their #include."""
from pathlib import Path
import re

SOURCE = Path(__file__).resolve().parents[1] / 'src/3ds_bottom_ui.c'
PIECE = re.compile(r'^#include "3ds_bottom_(\w+)\.inc"\n', re.M)


def pieces_of(text):
    """The pieces a text includes, in order."""
    return PIECE.findall(text)


def read_bottom(path=SOURCE):
    """The file with its pieces in place, and theirs in turn (a piece may
    include another, as the options include their help)."""
    path = Path(path)
    text = path.read_text(encoding='utf-8')
    folder = path.parent
    included = set()

    def expand(line):
        included.add(line[1])
        return PIECE.sub(expand, (folder / f'3ds_bottom_{line[1]}.inc').read_text(encoding='utf-8'))

    text = PIECE.sub(expand, text)
    left_out = {piece.stem[len('3ds_bottom_'):] for piece in folder.glob('3ds_bottom_*.inc')} - included
    if left_out:
        raise ValueError(f'pieces {path.name} does not include: {sorted(left_out)}')
    return text
