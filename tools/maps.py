#!/usr/bin/env python3
"""Works out where the places of the walking levels are, and writes src/maps.inc.

    tools/maps.py <folder with the files of CRSHOCK from both discs> src/maps.inc

The game has no map. What its files have is a graph: nodes, videos that lead from one to the next, and the
compass heading at each node. That is enough:

- Turning left or right leaves you where you are, so nodes joined by turns are one place.
- A walk moves you by a distance that belongs to its video, in the direction you face when it starts. The same
  video is used in many corridors and always moves you as far.
- So the places are the unknowns of a system of equations, one for each walk, solved by least squares.

Level 1 comes out flat, with 172 places. Level 2 is three mazes, each to scale, whose doors contradict each
other: they are kept apart and the doors get numbers. The films of doors, fights and falls say in which
direction they lead but not how far, so a few places that only a film leads to are put where there is room.

Needs numpy.
"""
import collections
import struct
import sys

import numpy as np

WALKS = (0x101, 0x108, 0x110)
TURNS = (0x102, 0x104)
LOOKS = (0x120, 0x140)
# These do not lead anywhere: ends, tunes, monsters, flags, timers, pick-ups.
NO_LINK = {0, 3, 4, *range(0x200, 0x206), 0x301, 0x303, 0x304, *range(0x600, 0x603), 0x604, 0x606}
AMBUSH = (0x607, 0x608)
SHOOT = 0x305

Link = collections.namedtuple("Link", "start op video to frames")


def ahead(facing):
    a = facing * np.pi / 8
    return np.array([np.sin(a), -np.cos(a)])


def frame(facing):
    """Turns (ahead, right) into (east, south)."""
    f = ahead(facing)
    return np.array([f, [-f[1], f[0]]]).T


class Groups:
    """Union-find."""

    def __init__(self, items):
        self.up = {i: i for i in items}

    def find(self, i):
        while self.up[i] != i:
            self.up[i] = self.up[self.up[i]]
            i = self.up[i]
        return i

    def join(self, a, b):
        self.up[self.find(a)] = self.find(b)

    def lists(self):
        out = collections.defaultdict(list)
        for i in sorted(self.up):
            out[self.find(i)].append(i)
        return sorted(out.values(), key=lambda g: (-len(g), g[0]))


class Level:
    def __init__(self, folder, number):
        with open(f"{folder}/BIN/_LEV{number}.B32", "rb") as f:
            self.b32 = f.read()
        with open(f"{folder}/LEVEL{number}.POS", "rb") as f:
            self.pos = [v for v, in struct.iter_unpack("<I", f.read())]
        self.dat = open(f"{folder}/LEVEL{number}.DAT", "rb")
        self.number = number
        self.lengths = {}
        self.follow()
        self.face()
        self.group()

    def entries(self, node):
        out = []
        while True:
            e = struct.unpack_from("<HhI", self.b32, node + 8 * len(out))
            out.append(e)
            if e[0] == 0:
                return out

    def length(self, video):
        if video not in self.lengths:
            n = 0
            if video >= 0 and self.pos[video] != 0xFFFFFFFF:
                self.dat.seek(self.pos[video])
                n = struct.unpack("<10H", self.dat.read(20))[6]
            self.lengths[video] = n
        return self.lengths[video]

    def follow(self):
        """Every node that can be reached, and the links between them."""
        self.nodes, self.links, todo = {}, [], [0]
        while todo:
            node = todo.pop()
            if node in self.nodes:
                continue
            entries = self.nodes[node] = self.entries(node)
            skip = False
            for op, param, to in entries:
                if skip or op in AMBUSH:  # takes two entries, and comes back
                    skip = not skip
                    continue
                if op in NO_LINK or to == 0xFFFF:
                    continue
                video = -1 if op == SHOOT else param
                self.links.append(Link(node, op, video, to, self.length(video)))
                todo.append(to)

    def face(self):
        """The heading is in the last entry. Where it is not set it stays as it was."""
        self.facing = {n: e[-1][1] & 15 for n, e in self.nodes.items() if e[-1][1] != -1}
        changed = True
        while changed:
            changed = False
            for l in self.links:
                if l.to not in self.facing and l.start in self.facing:
                    self.facing[l.to] = self.facing[l.start]
                    changed = True

    def group(self):
        """Nodes into places."""
        g = Groups(self.nodes)
        self.moves = []
        for l in self.links:
            turn = l.op in TURNS and l.frames < 75 or l.op in LOOKS and l.frames < 60 or l.frames < 12
            if turn:
                g.join(l.start, l.to)
            else:
                self.moves.append(l)
        self.places = g.lists()
        self.place = {n: i for i, p in enumerate(self.places) for n in p}
        # Places where nothing can be clicked are only passed through in a film.
        self.real = {i for i, p in enumerate(self.places)
                     if any(0x101 <= e[0] <= 0x140 for n in p for e in self.nodes[n])}

    def is_walk(self, l):
        return l.op in WALKS and l.video >= 0 and l.frames >= 12

    def solve(self, hold=3.0, rounds=20):
        """Positions from the walks. Each round trusts the walks that fitted badly less."""
        walks = [l for l in self.moves if self.is_walk(l) and self.place[l.start] != self.place[l.to]]
        key = lambda l: (l.video, (self.facing[l.to] - self.facing[l.start]) & 15)
        videos = {k: i for i, k in enumerate(sorted({key(l) for l in walks}))}
        guess = {key(l): 0.0 if key(l)[1] == 8 else l.frames / 71 for l in walks}
        n = len(self.places)
        size = 2 * (n + len(videos))
        weight = np.ones(len(walks))
        at = lambda i: [2 * i, 2 * i + 1]
        for _ in range(rounds):
            a, b = np.zeros((size, size)), np.zeros(size)
            for w, l in zip(weight, walks):
                j = np.hstack([-np.eye(2), np.eye(2), -frame(self.facing[l.start])])
                k = at(self.place[l.start]) + at(self.place[l.to]) + at(n + videos[key(l)])
                a[np.ix_(k, k)] += w * j.T @ j
            for v, i in videos.items():
                k = at(n + i)
                a[k, k] += hold
                b[k] += hold * np.array([guess[v], 0.0])
            a[range(2 * n), range(2 * n)] += 1e-7
            x = np.linalg.solve(a, b).reshape(-1, 2)
            miss = np.array([np.linalg.norm(x[self.place[l.to]] - x[self.place[l.start]]
                                            - frame(self.facing[l.start]) @ x[n + videos[key(l)]]) for l in walks])
            weight = 1 / np.maximum(miss, 0.03)
        self.at = {i: x[i] for i in self.real}
        self.miss = miss

    def join(self):
        """Links between places: walks, and films, which may pass through several nodes."""
        out = collections.defaultdict(list)
        for l in self.moves:
            out[self.place[l.start]].append(l)
        self.walks, self.films, self.owner = {}, {}, {i: i for i in self.real}
        for a in sorted(self.real):
            todo, seen = [], set()
            for l in out[a]:
                b = self.place[l.to]
                if b == a:
                    continue
                if self.is_walk(l) and b in self.real:
                    self.walks[a, b] = l
                else:
                    todo.append((l, l))
            while todo:
                first, l = todo.pop(0)
                b = self.place[l.to]
                if b in self.real:
                    if b != a:
                        self.films.setdefault((a, b), first)
                elif b not in seen:
                    seen.add(b)
                    self.owner.setdefault(b, a)
                    todo += [(first, m) for m in out[b]]
        self.films = {k: v for k, v in self.films.items() if k not in self.walks and k[::-1] not in self.walks}
        start, todo, seen = self.place[0], [self.place[0]], set()
        while start not in self.real:  # the level opens with films
            start = todo.pop(0)
            if start not in seen:
                seen.add(start)
                todo += [self.place[l.to] for l in out[start]]
        self.start = start
        for i in range(len(self.places)):
            self.owner.setdefault(i, start)

    def arrange(self):
        """Sheets: what walks join. Small pieces go to the sheet a film leads to them from."""
        g = Groups(self.real)
        for a, b in self.walks:
            g.join(a, b)
        pieces = g.lists()
        sheets = [p for p in pieces if len(p) >= 12] or pieces[:1]
        rest = [p for p in pieces if p not in sheets]
        moved = True
        while rest and moved:
            moved = False
            for piece in list(rest):
                if self.hang(piece, sheets):
                    rest.remove(piece)
                    moved = True
        assert not rest, rest
        self.sheet = {i: k for k, s in enumerate(sheets) for i in s}
        for k, s in enumerate(sheets):
            corner = np.min([self.at[i] for i in s], axis=0)
            for i in s:
                self.at[i] = self.at[i] - corner

    def hang(self, piece, sheets):
        for (a, b), first in sorted(self.films.items()):
            for known, new, sign in ((a, b, 1), (b, a, -1)):
                sheet = next((s for s in sheets if known in s), None)
                if new not in piece or sheet is None:
                    continue
                for far in (1, 0.7, 1.4, 0.5, 2, 2.6):
                    by = self.at[known] + sign * far * ahead(self.facing[first.start]) - self.at[new]
                    if all(np.linalg.norm(self.at[i] + by - self.at[j]) > 0.45 for i in piece for j in sheet):
                        for i in piece:
                            self.at[i] = self.at[i] + by
                        sheet += piece
                        return True
        return False

    def lanes(self, a, b):
        """Is there a way back beside the walk from a to b?"""
        d, middle = self.at[b] - self.at[a], (self.at[a] + self.at[b]) / 2
        for x, y in self.walks:
            if self.sheet[x] != self.sheet[a]:
                continue
            e = self.at[y] - self.at[x]
            if d @ e < -0.6 * np.linalg.norm(d) * np.linalg.norm(e) and \
                    np.linalg.norm((self.at[x] + self.at[y]) / 2 - middle) < 0.8:
                return True
        return False

    def marks(self):
        out = collections.defaultdict(set)
        for i, p in enumerate(self.places):
            for n in p:
                ops = {e[0] for e in self.nodes[n]}
                for op, param, _ in self.nodes[n]:
                    if op == 0x200:
                        out[self.owner[i]].add("Fight")
                    if op == 0x606:
                        out[self.owner[i]].add("Health" if param else "Ammo")
                    if op == SHOOT:
                        out[self.owner[i]].add("Scene")
                    if op == 3:  # on level 2 it takes two: one starts the countdown, one gets out
                        out[self.owner[i]].add("Countdown" if 0x602 in ops else "Exit")
        return out


def write(level, out):
    real = sorted(level.real)
    index = {i: k for k, i in enumerate(real)}
    marks = level.marks()
    doors, numbers = collections.defaultdict(list), {}
    links = []
    for (a, b) in sorted(level.walks):
        if (b, a) not in level.walks:
            links.append((index[a], index[b], "Walk" if level.lanes(a, b) else "WalkOneWay"))
        elif a < b:
            links.append((index[a], index[b], "Walk"))
    for (a, b) in sorted(level.films):
        two = (b, a) in level.films
        if level.sheet[a] == level.sheet[b]:
            if not two or a < b:
                links.append((index[a], index[b], "Film" if two else "FilmOneWay"))
        else:
            n = numbers.setdefault(tuple(sorted((a, b))), len(numbers) + 1)
            doors[a].append((n, "true"))
            if not two:
                doors[b].append((n, "false"))
    n = level.number
    out.write(f"constexpr MapPlace PLACES{n}[] = {{\n")
    for i in real:
        x, y = level.at[i]
        m = " | ".join(sorted(marks[i])) or "0"
        out.write(f"    {{{level.sheet[i]}, {x:.2f}f, {y:.2f}f, {m}}},\n")
    out.write(f"}};\nconstexpr MapLink LINKS{n}[] = {{\n")
    for a, b, kind in links:
        out.write(f"    {{{a}, {b}, MapLink::{kind}}},\n")
    out.write(f"}};\nconstexpr MapDoor DOORS{n}[] = {{\n")
    for i in real:
        for number, leads in doors[i]:
            out.write(f"    {{{index[i]}, {number}, {leads}}},\n")
    if not numbers:
        out.write("    {0, 0, false},\n")
    out.write(f"}};\nconstexpr MapNode NODES{n}[] = {{\n")
    for node in sorted(level.nodes):
        out.write(f"    {{0x{node:04x}, {index[level.owner[level.place[node]]]}}},\n")
    out.write("};\n")
    print(f"level {n}: {len(real)} places on {max(level.sheet.values()) + 1} sheets, {len(links)} links, "
          f"{len(numbers)} doors, misfit of the walks: median {np.median(level.miss):.3f}, "
          f"over 0.3: {(level.miss > 0.3).sum()} of {len(level.miss)}")


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    with open(sys.argv[2], "w") as out:
        out.write("// Written by tools/maps.py.\n// clang-format off\n")
        for n in 1, 2, 3:
            level = Level(sys.argv[1], n)
            level.solve()
            level.join()
            level.arrange()
            write(level, out)


main()
