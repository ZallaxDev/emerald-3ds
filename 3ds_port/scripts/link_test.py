#!/usr/bin/env python3
"""Two or more emulators playing together, from a script.

    link_test.py SCENARIO... [--set voxel=0] [--old] [--players N] [--keep]
    link_test.py --list

Everything runs in a sandbox: its own processes, a network with nothing but a
loopback, a session bus of its own, none of the desktop's sockets and the disk
read-only but for LINK_TEST_DIR, so that no window can reach the user's screen,
no program the user's settings, and all of it dies with the script. In it, each player is an Azahar with a folder of its own (card, save, console id,
MAC address) on a virtual screen of its own, and a room of Azahar's joins them. The
game must be built with TEST_FLAGS=-DCTR_LINK_TEST (src/3ds_link_test.inc has
the commands), and each player gets a play script written here, names in
braces turned into addresses of that build's ELF: {Name}, or {file:Name} for
a static several files have.

A run fails when a script times out, a game stops or logs an error, or the
emulator reports an access to unmapped memory: on a console that is the
crash, the emulator carries on.

Environment: LINK_TEST_DIR (default ~/.cache/multi062/az), with
squashfs-root (Azahar extracted), base/config, base/data (a card with a save
that has a party and the Pokedex, dspfirm.cdc).
Needs bwrap, dbus-run-session, Xvfb, ffmpeg and AT-SPI (python-gobject): the
join dialog has no command line, so it is filled in through accessibility.
"""
import argparse, ctypes, fcntl, glob, os, re, shutil, signal, subprocess, sys, time

PORT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DIR = os.path.expanduser(os.environ.get('LINK_TEST_DIR', '~/.cache/multi062/az'))
READELF = os.path.expanduser(os.environ.get('DEVKITARM', '~/devkitpro/devkitARM')) + '/bin/arm-none-eabi-readelf'
CARD = 'sdmc/3ds/emerald3ds'
ROOM_PORT = 24872
SCREEN = 70  # the first player's virtual screen
A, B, SELECT, START, RIGHT, LEFT, UP, DOWN, R, L = (1 << i for i in range(10))


# ---- Names -----------------------------------------------------------------

class Symbols:
    def __init__(self, elf):
        self.all, self.files, where = {}, {}, ''
        out = subprocess.run([READELF, '-sW', elf], capture_output=True, text=True, check=True).stdout
        for line in out.splitlines():
            part = line.split()
            if len(part) < 8 or not part[0][:-1].isdigit():
                continue
            value, kind, name = int(part[1], 16), part[3], part[7]
            if kind == 'FILE':
                where = os.path.splitext(os.path.basename(name))[0]
            elif kind in ('FUNC', 'OBJECT', 'NOTYPE') and not name.startswith('$'):
                self.all.setdefault(name, set()).add(value)
                if part[4] == 'LOCAL':
                    self.files[where + ':' + name] = value

    def __getitem__(self, name):
        if ':' in name:
            return self.files[name]
        found = self.all[name]
        if len(found) != 1:
            raise KeyError(f'{name}: {len(found)} of them, name the file')
        return next(iter(found))

    def fill(self, text):
        return re.sub(r'\{([\w:.]+)\}(?:\+(\d+))?', lambda m: hex(self[m[1]] + int(m[2] or 0)), text)


def constants():
    """The game's constants a script needs: maps, species, items, flags."""
    names = {}
    for file in ('map_groups', 'species', 'items', 'flags', 'moves', 'vars', 'opponents'):
        for line in open(f'{PORT}/../include/constants/{file}.h'):
            m = re.match(r'#define\s+(\w+)\s+(.+?)\s*(//.*|/\*.*)?$', line)
            if m:
                names.setdefault(m[1], m[2])

    def value(name):
        text = re.sub(r'\b[A-Z_][A-Z0-9_]*\b', lambda m: str(value(m[0])), names[name])
        return eval(text)
    return value


C = constants()


# ---- What a player does ----------------------------------------------------

class Player:
    """The script of one player; every method adds lines to it."""
    def __init__(self, index, options):
        self.i, self.options, self.lines, self.here = index, options, [], None

    def add(self, *lines):
        self.lines += lines
        return self

    def mark(self, text):
        return self.add('l MARK ' + text)

    def wait(self, frames):
        return self.add(f'w {frames}')

    def press(self, key, hold=4, rest=12):
        return self.add(f'k {key} {hold}', f'w {rest}')

    def until(self, cond, frames=3600):
        return self.add(f'u {frames} {cond}')

    def mash(self, cond, frames=3600, key=A, every=16):
        return self.add(f'm {key} {every} {frames} {cond}')

    def on_map(self, name):
        value = C(name)
        return f'd p2 {{gSaveBlock1Ptr}} 4 0xFFFF {(value >> 8) | (value & 0xFF) << 8}'

    FIELD = 'cb {CB2_Overworld}'
    CHOICE = 't {Task_HandleMultichoiceInput}'

    def boot(self, party=None):
        self.add('s speed=1', *(f's {s}' for s in self.options.set))
        self.mash(self.FIELD, 7200, every=40).wait(120)
        name = ['ANNA', 'BRUNO', 'CLEO', 'DAVID'][self.i]
        for k, ch in enumerate(name.ljust(8, '\0')):
            self.add(f'p p1 {{gSaveBlock2Ptr}} {k} {0xFF if ch == chr(0) else 0xBB + ord(ch) - 65}')
        self.add(f'p p1 {{gSaveBlock2Ptr}} 8 {self.i & 1}', f'p p2 {{gSaveBlock2Ptr}} 10 {12345 + 1111 * self.i}')
        for flag in ('FLAG_SYS_POKEDEX_GET', 'FLAG_SYS_POKEMON_GET', 'FLAG_VISITED_MAUVILLE_CITY', 'FLAG_SYS_GAME_CLEAR'):
            self.add(f'c {{FlagSet}} {C(flag)}')
        self.add('c {EnableNationalPokedex}')
        for item, count in (('ITEM_POWDER_JAR', 1), ('ITEM_ORAN_BERRY', 20), ('ITEM_PECHA_BERRY', 20)):
            self.add(f'c {{AddBagItem}} {C(item)} {count}')
        self.party(party or [('SPECIES_DODRIO', 30), ('SPECIES_PIKACHU', 28), ('SPECIES_KADABRA', 30)] if self.i & 1
                   else party or [('SPECIES_MACHOKE', 30), ('SPECIES_DODRIO', 29), ('SPECIES_PLUSLE', 25)])
        return self

    def party(self, mons):
        self.add('c {ZeroPlayerPartyMons}')
        for k, (species, level) in enumerate(mons):
            self.add(f'c {{CreateMon}} {{gPlayerParty}}+{100 * k} {C(species)} {level} 32 0 0 0 0')
        return self.add('c {CalculatePlayerPartyCount}')

    def warp(self, name, x, y):
        value = C(name)
        self.add(f'c {{SetWarpDestination}} {value >> 8} {value & 0xFF} 0xFF {x} {y}', 'c {WarpIntoMap}',
                 'c {SetMainCallback2} {CB2_LoadMap}')
        return self.until('!' + self.FIELD, 60).until(self.FIELD, 1800).until(self.on_map(name)).wait(90)

    def choose(self, n, frames=3600):
        """The n-th entry of the next multichoice, the messages before it skipped."""
        self.mash(self.CHOICE, frames).wait(20)
        for _ in range(n):
            self.press(DOWN)
        return self.press(A).until('!' + self.CHOICE, 120)

    def direct_corner(self, *service):
        # Nor all at the counter at once: Azahar broadcasts its answer to a
        # console that joins, and another that is joining takes the number in
        # it for its own (a 3DS answers only the one). Neither hears the other.
        if self.i > 1:
            self.wait(300 * (self.i - 1))
        self.warp('MAP_LILYCOVE_CITY_POKEMON_CENTER_2F', 10, 4).press(UP).press(A)
        for n in service:
            self.choose(n)
        # Save, then lead (the first player) or join, one after another: the
        # order gives the places in the room.
        if self.i > 1:
            self.wait(420 * (self.i - 1))
        return self.choose(1 if self.i == 0 else 0, 7200)

    def quit(self):
        return self.mark('END').add('q')


def at(axis, value):
    return f'd p2 {{gSaveBlock1Ptr}} {2 * axis} 0xFFFF {value}'


def walk(p, *to):
    """From tile to tile, one axis at a time: ('x', 4), ('y', 5)."""
    now = dict(p.here)
    for axis, value in to:
        if now[axis] != value:
            key = (RIGHT if value > now[axis] else LEFT) if axis == 'x' else (DOWN if value > now[axis] else UP)
            p.add(f'h {key} 600 {at("xy".index(axis), value)}').wait(20)
            now[axis] = value
    p.here = now
    return p


def group(p, cond, frames=7200):
    """Through a group of any size: START is how its leader closes it."""
    return p.add(f'f {31 + p.i} {A | START} {frames} {cond}') if p.i == 0 else p.mash(cond, frames)


def enter(p, name, x, y):
    """The room of a Direct Corner service, each player on their own tile."""
    group(p, p.on_map(name)).until(p.FIELD, 1800).wait(120).mark('room')
    p.here = {'x': x + p.i, 'y': y}
    return p


def leave(p, *to):
    """Out through the door: down, YES, and back at the counter."""
    walk(p, *to)
    p.press(DOWN, 40, 30).mash(p.on_map('MAP_LILYCOVE_CITY_POKEMON_CENTER_2F'), 3600).until(p.FIELD, 1800)
    return p.wait(240).mark('back')


def play(p, seed=1, frames=30000, keys=A | B | UP | DOWN | LEFT | RIGHT, until=None):
    """Keys at random (B leaves the party screen): enough to get through a battle."""
    return p.add(f'f {seed * 7919 + p.i * 104729} {keys} {frames} {until or p.FIELD}')


def trade_center(p):
    """Three trades, one that evolves both, a cancel, and out."""
    p.boot().direct_corner(0)
    enter(p, 'MAP_TRADE_CENTER', 5, 8)
    walk(p, ('y', 7), ('x', (4, 7)[p.i]))
    p.add(f'h {UP} 600 cb {{CB2_TradeMenu}}')
    for n in range(3):
        p.wait(150).press(A, 4, 30).press(DOWN, 4, 12).press(A)
        p.mash('!cb {CB2_TradeMenu}', 3600).mark(f'trade {n}').mash('cb {CB2_TradeMenu}', 9000, every=40)
    p.wait(150).press(RIGHT, 4, 20).press(UP, 4, 20).press(A, 4, 40).press(A).until(p.FIELD, 3600).wait(120).mark('seat left')
    p.here = {'x': (4, 7)[p.i], 'y': 5}
    leave(p, ('y', 7), ('x', 5 + p.i))


# Few, and given to blowing up, for a battle that ends soon.
QUICK = ([('SPECIES_ELECTRODE', 30), ('SPECIES_PLUSLE', 14)], [('SPECIES_ELECTRODE', 30), ('SPECIES_KADABRA', 16)])


def colosseum(mode):
    def scenario(p):
        p.boot(QUICK[p.i & 1]).direct_corner(1, mode)
        name = 'MAP_BATTLE_COLOSSEUM_4P' if mode == 2 else 'MAP_BATTLE_COLOSSEUM_2P'
        enter(p, name, 5 if mode == 2 else 6, 8)
        spot = ((3, 4), (10, 4), (3, 6), (10, 6))[p.i] if mode == 2 else ((3, 5), (10, 5))[p.i]
        # Players block one another, and the first place they step on is theirs.
        walk(p, ('y', 5 if mode == 2 and p.i < 2 else 7), ('x', spot[0]))
        if mode == 2:
            p.add(f'h {UP} 600 cb {{CB2_UpdatePartyMenu}}').wait(60)
            for _ in range(2):
                p.press(A, 4, 40).press(A, 4, 40).press(DOWN, 4, 20)
            p.press(START, 4, 30).mash('!cb {CB2_UpdatePartyMenu}', 1800)
        else:
            p.add(f'h {UP} 600 {at(1, spot[1])}')
        p.until('cb {BattleMainCB2}', 5400).mark('battle')
        play(p, 3).mark('battle over').wait(300)
        p.here = {'x': spot[0], 'y': spot[1]}
        if mode == 2 and p.i < 2:  # round the places in front of theirs
            walk(p.wait(300), ('x', (4, 9)[p.i]))
        leave(p, ('y', 7), ('x', (5 if mode == 2 else 6) + p.i))
    return scenario


single, double, multi = colosseum(0), colosseum(1), colosseum(2)
single.__name__, double.__name__, multi.__name__, multi.players = 'single', 'double', 'multi', 4


def record_corner(p):
    p.boot().direct_corner(2)
    enter(p, 'MAP_RECORD_CORNER', 8, 9)
    # Round the spots of the third and the fourth player.
    walk(p, ('y', 8), ('x', (5, 14)[p.i]), ('y', 4), ('x', (6, 13)[p.i])).mark('spot')
    p.wait(1800).press(A).press(A).wait(600)
    leave(p, ('x', (5, 14)[p.i]), ('y', 8), ('x', 8 + p.i))


def game(p, frames, keys):
    """A minigame: played for a while, then A and B at random, for results that
    only A passes, until someone says no to another one."""
    p.add(f'f {5 + p.i} {keys} {frames + 1} a {frames}').mark('stopping')
    return p.add(f'f {50 + p.i} {A | B} 30000 {p.FIELD}').mark('field').wait(300)


def berry_crush(p):
    p.boot().direct_corner(3)
    group(p, '!' + p.FIELD).mark('game')
    game(p, 6000, A)


def minigame(which):
    def scenario(p):
        p.boot([('SPECIES_DODRIO', 30), ('SPECIES_PIKACHU', 28), ('SPECIES_PLUSLE', 25)])
        p.warp('MAP_MOSSDEEP_CITY_GAME_CORNER_1F', 6, 4).press(UP).press(A).choose(which)
        p.mash('cb {CB2_UpdatePartyMenu}', 1800).wait(60)
        if which == 0:
            p.press(DOWN, 4, 20)
        p.press(A).choose(1 if p.i == 0 else 0, 7200)
        group(p, '!' + p.FIELD).mark('game')
        game(p, 6000, A | LEFT | RIGHT | UP)
    return scenario


jump, dodrio = minigame(0), minigame(1)
jump.__name__, dodrio.__name__, dodrio.players = 'jump', 'dodrio', 3  # it takes three


def berry_blender(p):
    p.boot().add(f'c {{AddBagItem}} {C("ITEM_POKEBLOCK_CASE")} 1')
    p.warp('MAP_LILYCOVE_CITY_CONTEST_LOBBY', 23, 6).press(UP).press(A)
    p.choose(1 if p.i == 0 else 0, 9000)
    group(p, '!' + p.FIELD, 9000).mark('blender')
    for again in (True, False):
        p.add(f'f {5 + p.i} {A} 4001 a 4000')
        if p.i == 0:  # its bar full: nobody blends well at random
            p.add('p p2 {sBerryBlender} 278 1000')
        if again:  # A says yes to another
            p.mash('!cb {CB2_PlayBlender}', 3600).mash('cb {CB2_PlayBlender}', 9000).mark('again')
    # Its results take only an A, its question (gameEndState 10) a B for no.
    p.mash('d p1 {sBerryBlender} 99 0xFF 10', 9000).mark('stopping').wait(30).press(B)
    p.mash(p.FIELD, 9000).mark('field').wait(300)


def uroom(state):
    """sWirelessLinkMain.uRoom->state, a UR_STATE_*."""
    return f'd p1 {{sWirelessLinkMain}} 20 0xFF {state}'


UR_MAIN, UR_ASK = 4, 6


def pick_half(p):
    """Two of the party for a battle of the Union Room or of four."""
    p.until('cb {CB2_UpdatePartyMenu}', 3600).wait(60)
    p.press(A, 4, 40).press(A, 4, 40).press(DOWN, 4, 20).press(A, 4, 40).press(A, 4, 40)
    return p.press(START, 4, 30).mash('!cb {CB2_UpdatePartyMenu}', 1800)


def chat(p):
    """Anything at all for a while, then out: the first player's leaving ends it."""
    p.until('!' + p.FIELD, 3600).wait(300).mark('chat')
    p.add(f'f {77 + p.i} {A | UP | DOWN | LEFT | RIGHT | R | START | SELECT} 4000 a 3000').mark('chat out')
    return chat_out(p)


def chat_out(p):
    """B clears what is written (15 letters at most), then asks about leaving
    and takes it back in turns: one of the two counts ends on the question."""
    p.wait(200 * p.i)
    for presses in (20, 21):
        for _ in range(presses):
            p.press(B, 4, 40)
        # Its cursor starts on NO; the first player is asked twice.
        p.wait(120).press(UP).press(A, 4, 120).press(UP).press(A, 4, 120)
    return p.add(f'f {99 + p.i} {A | B | UP} 20000 {p.FIELD}').wait(300)


def into_union_room(p, party=None):
    p.boot(party or QUICK[p.i & 1]).warp('MAP_LILYCOVE_CITY_POKEMON_CENTER_2F', 6, 4).press(UP).press(A)
    p.choose(0, 7200).mash(p.on_map('MAP_UNION_ROOM'), 5400).until(p.FIELD, 1800)
    p.until(uroom(UR_MAIN), 1800).wait(600).mark('room')
    p.here = {'x': 7, 'y': 11}
    return p


def union_room(p):
    """The first player talks to the second: the card, a battle, the chat."""
    into_union_room(p)
    if p.i == 0:
        walk(p, ('y', 6), ('x', 5)).press(LEFT)
        p.mash(uroom(UR_ASK), 14000, every=24).wait(30).press(A).mark('card').wait(60)
        p.mash(uroom(UR_ASK), 3600, every=40).wait(30).press(DOWN).press(A).mark('battle asked')
    else:
        p.mash('!' + p.FIELD, 20000, every=40)
    pick_half(p).until('cb {BattleMainCB2}', 5400).mark('battle')
    play(p, 9).mark('battle over').until(uroom(UR_MAIN), 1800).wait(600)
    if p.i == 0:
        # Off the other one's place, where the press that turned the player may
        # have led it: the game lets nobody appear under its own player. Then
        # they stroll about a tile round it.
        p.add(f'h {RIGHT} 600 {at(0, 5)}').wait(20).press(LEFT)
        p.mash(uroom(UR_ASK), 14000, every=24).wait(30).press(DOWN).press(DOWN).press(A).mark('chat asked')
    else:
        p.mash('!' + p.FIELD, 20000, every=40)
    chat(p).mark('room again')


def union_trade(p):
    """The second player puts a POKéMON on the trading board; the first asks for it."""
    into_union_room(p, ([('SPECIES_ZIGZAGOON', 12), ('SPECIES_PLUSLE', 14)], [('SPECIES_ABRA', 15), ('SPECIES_KADABRA', 16)])[p.i])
    on_board = '!d 2 {gHostRfuGameData}+8 0x3FF 0'
    if p.i == 1:  # the attendant: REGISTER, the first one, for a NORMAL type
        walk(p, ('y', 9), ('x', 2), ('y', 3), ('x', 3)).press(UP).press(A)
        p.mash(on_board, 6000, every=40).mark('on the board')
        p.mash(uroom(UR_MAIN), 1800, B, 24).wait(30).press(LEFT)  # nobody there to talk to
    else:
        walk(p, ('y', 9), ('x', 2), ('y', 2)).press(UP).wait(3000)
    # A all the way: the board, YES, a POKéMON, and again if it came to nothing.
    p.mash('cb {CB2_UpdateLinkTrade}', 20000, every=40).mark('trade').mash(p.FIELD, 20000).until(uroom(UR_MAIN), 1800).wait(300).mark('room again')


def union_chat(p):
    """Straight to the chat, a word, and out."""
    into_union_room(p)
    if p.i == 0:
        walk(p, ('y', 6), ('x', 5)).press(LEFT)
        p.mash(uroom(UR_ASK), 14000, every=24).wait(30).press(DOWN).press(DOWN).press(A)
    else:
        p.mash('!' + p.FIELD, 20000, every=40)
    p.until('!' + p.FIELD, 3600).wait(300).mark('chat').press(A, 4, 60).press(START, 4, 240)
    chat_out(p).mark('room again')


def union_walk(p):
    """The first player walks about while the second stays: for the pictures."""
    into_union_room(p)
    if p.i == 0:
        walk(p, ('y', 8), ('x', 4), ('y', 9), ('x', 10), ('y', 8), ('x', 11), ('y', 5)).wait(600)
    else:
        p.wait(1500)


def link_contest(p):
    """A contest of the two of them and two of the game's, to its end."""
    p.boot().warp('MAP_LILYCOVE_CITY_CONTEST_LOBBY', 15, 4).press(UP).press(A)
    p.choose(0).choose(0, 7200).choose(0).mash('cb {CB2_UpdatePartyMenu}', 1800).wait(60).press(A)
    p.choose(1 if p.i == 0 else 0, 3600)
    group(p, '!' + p.on_map('MAP_LILYCOVE_CITY_CONTEST_LOBBY'), 9000).mark('hall')
    p.mash('!' + p.FIELD, 9000).mark('contest')
    return p.mash(p.on_map('MAP_LILYCOVE_CITY_CONTEST_LOBBY'), 40000).until(p.FIELD, 1800).wait(300)


def in_vain(service_too):
    """At a counter with nobody to play with: it must say so or let the player
    give up (B), and leave them free to walk."""
    def scenario(p):
        p.boot()
        if service_too(p):
            p.direct_corner(1, 0)
        else:  # once the other one waits
            p.warp('MAP_LILYCOVE_CITY_POKEMON_CENTER_2F', 10, 4).wait(1200).press(UP).press(A)
        p.mark('waiting').wait(1500).mark('giving up').mash('a 1500', 1501, B)
        p.add(f'h {LEFT} 600 {at(0, 9)}').mark('free')
    return scenario


# The second player with another build of the game, later than the first or
# with them; and with an emulator that joined no room.
other_build, other_build_at_once, no_room = in_vain(lambda p: p.i == 0), in_vain(lambda p: True), in_vain(lambda p: True)
other_build.__name__, other_build_at_once.__name__, no_room.__name__ = 'other_build', 'other_build_at_once', 'no_room'
other_build.other_build = other_build_at_once.other_build = no_room.no_room = 1


def dropped(base, mark, who, seconds):
    """That player's console off so long after the mark: the other one says
    so and goes on, through the title screen if need be."""
    def scenario(p):
        base(p)
        # A player without the mark is the one talked to in the room: A answers.
        at = next(line for line in ('l MARK ' + mark, 'l MARK room') if line in p.lines)
        p.lines = p.lines[:p.lines.index(at) + 1]
        p.mash('a 4800', 4801, every=50)
    scenario.players = getattr(base, 'players', 2)
    scenario.drop, scenario.__name__ = (who, mark, seconds), f'drop_{base.__name__}_{mark.replace(" ", "_")}_{who}'
    return scenario


DROPS = [dropped(base, mark, who, seconds) for base, mark, seconds in (
    (trade_center, 'room', 1), (trade_center, 'trade 0', 0), (trade_center, 'trade 0', 12), (single, 'battle', 8),
    (berry_crush, 'game', 12), (jump, 'game', 12), (dodrio, 'game', 12), (berry_blender, 'blender', 15),
    (union_room, 'room', 1), (union_room, 'card', 2), (union_room, 'chat', 3), (link_contest, 'contest', 15))
    for who in (0, 1)]
for f in DROPS:
    if f.drop[2] == 0:
        f.__name__ += '_at_once'


SCENARIOS = {f.__name__: f for f in (trade_center, single, double, multi, record_corner, berry_crush, jump, dodrio,
                                     berry_blender, union_room, union_trade, union_chat, union_walk, link_contest,
                                     other_build, other_build_at_once, no_room, *DROPS)}


# ---- The emulators ---------------------------------------------------------

def sh(*args, **kw):
    return subprocess.run(args, capture_output=True, text=True, **kw).stdout


def join(player, seconds=90):
    """Multiplayer > Direct connect of that Azahar, its fields from its settings."""
    import gi
    gi.require_version('Atspi', '2.0')
    from gi.repository import Atspi

    def walk(node, depth=0):
        if node is None or depth > 14:
            return
        yield node
        for k in range(min(node.get_child_count(), 200)):
            try:
                yield from walk(node.get_child_at_index(k), depth + 1)
            except Exception:
                pass

    def app():
        desk = Atspi.get_desktop(0)
        for k in range(desk.get_child_count()):
            a = desk.get_child_at_index(k)
            if a and a.get_process_id() in player.pids():
                return a

    def act(node):
        node.get_action_iface().do_action(0)

    end, opened = time.time() + seconds, 0
    while time.time() < end:
        try:
            a = app()
            for node in walk(a):
                role, name = node.get_role_name(), (node.get_name() or '').replace('&', '')
                if 'button' in role and name in ('Connect', 'Conectar'):
                    act(node)
                    return True
            if time.time() - opened > 5:
                for node in walk(a):
                    if 'menu item' in node.get_role_name() and re.search(r'Direct|directa', node.get_name() or ''):
                        opened = time.time()
                        act(node)
                        break
        except Exception as e:
            print('  join:', e)
        time.sleep(.5)
    return False


# A session bus that starts nothing but accessibility: no portals, no desktop.
BUS = """<!DOCTYPE busconfig PUBLIC "-//freedesktop//DTD D-Bus Bus Configuration 1.0//EN"
 "http://www.freedesktop.org/standards/dbus/1.0/busconfig.dtd">
<busconfig><type>session</type><listen>unix:tmpdir=/tmp</listen><servicedir>/tmp/services</servicedir>
<policy context="default"><allow send_destination="*" eavesdrop="true"/><allow eavesdrop="true"/><allow own="*"/></policy>
</busconfig>"""


def sandboxed():
    """This script again in the sandbox, in place of this process."""
    run, gpus = f'/run/user/{os.getuid()}', glob.glob('/dev/dri/render*') + glob.glob('/dev/nvidia*')
    os.environ['LINK_TEST_INSIDE'] = '1'
    os.execvp('bwrap', [
        'bwrap', '--ro-bind', '/', '/', '--bind', DIR, DIR, '--dev', '/dev', *(a for g in gpus for a in ('--dev-bind', g, g)), '--proc', '/proc',
        '--tmpfs', '/tmp', '--tmpfs', '/run', '--perms', '0700', '--dir', run, '--unshare-net', '--unshare-pid',
        '--unshare-ipc', '--die-with-parent', '--setenv', 'XDG_RUNTIME_DIR', run,
        '--setenv', 'ATSPI_DBUS_IMPLEMENTATION', 'dbus-daemon',
        *(a for name in ('WAYLAND_DISPLAY', 'DISPLAY', 'HYPRLAND_INSTANCE_SIGNATURE', 'DBUS_SESSION_BUS_ADDRESS')
          for a in ('--unsetenv', name)),
        'sh', '-c', 'printf %s "$0" > /tmp/bus.conf; mkdir /tmp/services; '
        'cp /usr/share/dbus-1/services/org.a11y.Bus.service /tmp/services; exec dbus-run-session --config-file=/tmp/bus.conf -- "$@"', BUS, sys.executable, '-B', *sys.argv])


class Room:
    def __init__(self):
        self.process = subprocess.Popen(
            [DIR + '/squashfs-root/AppRun', '--room', '--room-name', 'link test', '--port', str(ROOM_PORT),
             '--max_members', '8', '--preferred-app', 'link test', '--log-file', DIR + '/room.log'],
            stdin=subprocess.PIPE, stdout=open(DIR + '/room.out', 'w'), stderr=subprocess.STDOUT)
        time.sleep(1)

    def close(self):
        self.process.kill()
        self.process.wait()


class Emulator:
    def __init__(self, index, options):
        self.i, self.dir, self.options = index, f'{DIR}/p{index}', options
        self.log, self.read, self.lines, self.process = f'{self.dir}/data/{CARD}/port.log', 0, [], None
        self.screen = subprocess.Popen(['Xvfb', f':{SCREEN + index}', '-screen', '0', '900x640x24', '-nolisten', 'tcp'],
                                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

    def prepare(self, script, game):
        card = f'{self.dir}/data/{CARD}'
        if not os.path.isdir(self.dir):
            shutil.copytree(f'{DIR}/base', self.dir)
            # Its own console: Azahar makes a new id and address without these.
            shutil.rmtree(f'{self.dir}/data/nand', ignore_errors=True)
            shutil.rmtree(f'{self.dir}/data/sysdata', ignore_errors=True)
        for file in ('emerald3ds.sav', 'settings.txt', 'debug.txt'):
            shutil.copy(f'{DIR}/base/data/{CARD}/{file}', card)
        for file in ('port.log', 'perf.bin'):
            if os.path.exists(f'{card}/{file}'):
                os.remove(f'{card}/{file}')
        open(f'{card}/linktest.txt', 'w').write(script)
        ini, keys = f'{self.dir}/config/qt-config.ini', {
            'Multiplayer\\ip': '127.0.0.1',
            'Multiplayer\\port': str(ROOM_PORT), 'is_new_3ds': 'false' if self.options.old else 'true',
            'resolution_factor': '1', 'frame_limit': str(self.options.speed), 'check_for_update_on_start': 'false',
            'async_shader_compilation': 'false', 'confirmClose': 'false', 'pauseWhenInBackground': 'false', 'volume': '0'}
        text, out, done = open(ini).read().splitlines(), [], set()
        for line in text:
            key = line.split('=')[0]
            name = key.removesuffix('\\default')
            if name in keys:
                line = f'{key}=false' if key != name else f'{key}={keys[name]}'
                done.add(key)
            out.append(line)
        for name in keys:
            for key, value in ((name, keys[name]), (name + '\\default', 'false')):
                if key not in done and name.startswith('Multiplayer'):
                    at = next(k for k, l in enumerate(out) if l.startswith('Multiplayer\\'))
                    out.insert(at, f'{key}={value}')
        open(ini, 'w').write('\n'.join(out) + '\n')
        self.game = game

    def name(self):
        """The room goes by the console's user name, and refuses a second of the
        same; the console's configuration is there after its first start."""
        path = f'{self.dir}/data/nand/data/{"0" * 32}/sysdata/00010017/00000000/config'
        if not os.path.exists(path):
            return False
        data, own = open(path, 'rb').read(), f'LINKP{self.i}'.encode('utf-16le')
        if own not in data:
            assert 'AZAHAR'.encode('utf-16le') in data, path
            open(path, 'wb').write(data.replace('AZAHAR'.encode('utf-16le'), own))
        return True

    def start(self):
        if not self.name():
            self.launch()
            time.sleep(8)
            self.kill()
            assert self.name(), 'no console configuration'
            if os.path.exists(self.log):
                os.remove(self.log)
        self.launch()

    def launch(self):
        home = os.path.expanduser('~')
        self.process = subprocess.Popen(
            ['bwrap', '--dev-bind', '/', '/', '--tmpfs', f'{home}/.cache', '--bind', DIR, DIR, '--bind', f'{self.dir}/data', f'{home}/.local/share/azahar-emu',
             '--bind', f'{self.dir}/config', f'{home}/.config/azahar-emu', '--die-with-parent',
             f'{DIR}/squashfs-root/AppRun', self.game],
            env=dict(os.environ, DISPLAY=f':{SCREEN + self.i}', QT_QPA_PLATFORM='xcb', XDG_SESSION_TYPE='x11',
                     QT_LINUX_ACCESSIBILITY_ALWAYS_ON='1'),
            stdout=open(f'{self.dir}/out.txt', 'w'), stderr=subprocess.STDOUT)

    def pids(self):
        """The emulator's process and the ones that lead to it."""
        found = [self.process.pid]
        for pid in found:
            found += [int(p) for p in sh('pgrep', '-P', str(pid)).split()]
        return found

    def alive(self):
        return self.process.poll() is None

    def kill(self):
        if self.process and self.alive():
            for pid in reversed(self.pids()):
                try:
                    os.kill(pid, 9)
                except ProcessLookupError:
                    pass
            self.process.wait()

    def news(self):
        """The log's lines since the last call."""
        if not os.path.exists(self.log):
            return []
        with open(self.log, errors='replace') as f:
            f.seek(self.read)
            text = f.read()
        text = text[:text.rfind('\n') + 1]
        self.read += len(text.encode(errors='replace'))
        new = text.splitlines()
        self.lines += new
        return new

    def faults(self):
        """What the emulator says a console would have died of."""
        path, seen = f'{self.dir}/data/log/azahar_log.txt', {}
        for line in open(path, errors='replace') if os.path.exists(path) else ():
            if re.search(r'unmapped|Unhandled|unimplemented instr|<Critical>|svcBreak|Break reason', line, re.I) \
                    and 'GetServiceHandle' not in line and 'Audio.Sink' not in line:
                seen.setdefault(re.sub(r'^\[\s*[\d.]+\]\s*', '', line.strip())[:220], line.strip())
        return list(seen.values())


def front(player):
    """The game over the room's window, all over its screen (there is no window manager)."""
    x = ctypes.CDLL('libX11.so.6')
    x.XOpenDisplay.restype = ctypes.c_void_p
    display = ctypes.c_void_p(x.XOpenDisplay(f':{SCREEN + player.i}'.encode()))
    root, parent, count = ctypes.c_ulong(), ctypes.c_ulong(), ctypes.c_uint()
    windows, name = ctypes.POINTER(ctypes.c_ulong)(), ctypes.c_char_p()
    x.XDefaultRootWindow.restype = ctypes.c_ulong
    x.XQueryTree(display, ctypes.c_ulong(x.XDefaultRootWindow(display)), ctypes.byref(root), ctypes.byref(parent),
                 ctypes.byref(windows), ctypes.byref(count))
    for k in range(count.value):
        window = ctypes.c_ulong(windows[k])
        if x.XFetchName(display, window, ctypes.byref(name)) and (name.value or b'').startswith(b'Azahar 2'):
            x.XMoveResizeWindow(display, window, 0, 0, 900, 640)
            x.XRaiseWindow(display, window)
    x.XCloseDisplay(display)


def picture(players, path):
    """Every player's screen, side by side."""
    grabs = [a for p in players for a in ('-f', 'x11grab', '-video_size', '900x640', '-i', f':{SCREEN + p.i}')]
    sh('ffmpeg', '-y', '-loglevel', 'error', *grabs, '-filter_complex', f'hstack=inputs={len(players)}',
       '-frames:v', '1', path)


def run(name, options):
    symbols = Symbols(PORT + '/emerald3ds.elf')
    out = f'{DIR}/runs/{name}'
    shutil.rmtree(out, ignore_errors=True)
    os.makedirs(out)
    game = f'{DIR}/game.3dsx'
    shutil.copy(PORT + '/emerald3ds.3dsx', game)
    other = f'{DIR}/other.3dsx'
    if hasattr(SCENARIOS[name], 'other_build'):
        build, data = open(PORT + '/romfs/engine/build_id.bin', 'rb').read(), open(game, 'rb').read()
        assert data.count(build) == 1
        open(other, 'wb').write(data.replace(build, bytes(255 - b for b in build)))
    outside = getattr(SCENARIOS[name], 'no_room', None)
    room, players = Room(), []
    bad, begun = [], time.time()
    names = {v: k for k, vs in symbols.all.items() for v in vs}
    try:
        for i in range(options.players or getattr(SCENARIOS[name], 'players', 2)):
            script = Player(i, options)
            SCENARIOS[name](script)
            script.quit()
            text = symbols.fill('\n'.join(script.lines) + '\n')
            open(f'{out}/script{i}.txt', 'w').write('\n'.join(script.lines) + '\n')
            player = Emulator(i, options)
            player.prepare(text, other if i == getattr(SCENARIOS[name], 'other_build', None) else game)
            player.start()
            players.append(player)
        for p in players:
            if p.i != outside and not join(p):
                bad.append(f'player {p.i} found no way to join the room')
        for _ in range(20):
            if open(f'{DIR}/room.out').read().count('has joined') >= len(players) - (outside is not None):
                break
            time.sleep(.5)
        else:
            bad.append('not everyone joined the room')
        for p in players:
            front(p)
        ended, shot, last, off = set(), 0, time.time(), getattr(SCENARIOS[name], 'drop', None)
        while time.time() - begun < options.limit and len(ended) < len(players) and not bad:
            time.sleep(1)
            for p in players:
                for line in p.news():
                    last = time.time() if 'alive' not in line else last
                    m = re.search(r'callback (0x)?([0-9a-f]+)$', line)
                    if m:
                        line += ' ' + names.get(int(m[2], 16), '?')
                    if 'LINK' in line or 'local:' in line or 'rfu' in line or 'ERROR' in line:
                        if options.verbose or 'MARK' in line or 'TIMEOUT' in line or 'callback' in line:
                            print(f'  {time.time() - begun:4.0f} p{p.i} {line[:200]}', flush=True)
                    if 'TIMEOUT' in line:
                        bad.append(f'player {p.i}: {line}')
                    if off and len(off) == 3 and p.i == 0 and 'MARK ' + off[1] in line:
                        off = (*off, time.time() + off[2])
                    if 'MARK END' in line:
                        ended.add(p.i)
                if off and len(off) == 4 and p.i == off[0] and time.time() > off[3]:
                    print(f'  {time.time() - begun:4.0f} p{p.i} off', flush=True)
                    ended.add(p.i)
                    p.kill()
                    off = None
                if p.i not in ended and not p.alive():
                    bad.append(f'player {p.i}: the emulator is gone')
            if time.time() - shot > options.shots:
                shot = time.time()
                picture(players, f'{out}/{shot - begun:05.0f}.jpg')
        if len(ended) < len(players) and not bad:
            bad.append('out of time')
        picture(players, f'{out}/end.png')
    finally:
        for p in players:
            p.kill()
            p.screen.kill()
            p.screen.wait()
        room.close()
    for p in players:
        p.news()
        shutil.copy(p.log, f'{out}/port{p.i}.log') if os.path.exists(p.log) else None
        if os.path.exists(f'{p.dir}/data/log/azahar_log.txt'):
            shutil.copy(f'{p.dir}/data/log/azahar_log.txt', f'{out}/azahar{p.i}.log')
        bad += [f'player {p.i}: {line[:240]}' for line in p.faults()[:12]]
    print(f'{name}: {"FAILED" if bad else "ok"} ({time.time() - begun:.0f} s)')
    for line in bad:
        print('   ', line)
    return not bad


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('scenario', nargs='*')
    p.add_argument('--list', action='store_true')
    p.add_argument('--set', action='append', default=[], help='a setting for every player, key=value')
    p.add_argument('--old', action='store_true', help='Old 3DS')
    p.add_argument('--players', type=int)
    p.add_argument('--speed', type=int, default=100, help="the emulator's frame limit, per cent (0: none)")
    p.add_argument('--limit', type=int, default=900, help='seconds a scenario may take')
    p.add_argument('--shots', type=float, default=10, help='seconds between screenshots')
    p.add_argument('--verbose', '-v', action='store_true')
    options = p.parse_args()
    signal.signal(signal.SIGTERM, lambda *_: sys.exit(1))  # so that the emulators go too
    if options.list or not options.scenario:
        print(*SCENARIOS, sep='\n')
        return 0
    if 'LINK_TEST_INSIDE' not in os.environ:
        sandboxed()
    lock = open(DIR + '/lock', 'w')
    fcntl.flock(lock, fcntl.LOCK_EX)  # one run at a time in a folder
    return 0 if all([run(name, options) for name in options.scenario]) else 1


if __name__ == '__main__':
    sys.exit(main())
