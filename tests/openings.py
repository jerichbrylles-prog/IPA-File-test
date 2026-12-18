"""Regenerate CAPOpeningBook.hpp with python-chess. No runtime data files."""
from pathlib import Path
import chess

LINES = """A e4 c5 Nf3 d6 d4 cxd4 Nxd4 Nf6 Nc3 a6
A e4 e6 d4 d5 e5 c5 c3 Nc6
A d4 d5 Nf3 Nf6 e3 e6 Bd3 c5
A e4 e5 Nf3 Nc6 Bc4 Bc5 c3 Nf6 d3 d6
A e4 c6 d4 d5 Nc3 dxe4 Nxe4 Bf5
A e4 d5 exd5 Qxd5 Nc3 Qa5
A d4 d5 c4 e6 Nc3 Nf6 Bg5 Be7
A c4 e5 Nc3 Nf6 g3 d5
A e4 e5 Nf3 Nc6 Bb5 a6 Ba4 Nf6 O-O Be7
A e4 e5 Nf3 Nc6 d4 exd4 Nxd4 Bc5
A d4 Nf6 c4 e6
A e4 e5 Nf3 d6 d4 Nf6
B e4 e5 f4 d5
A Nf3 d5 g3 Nf6
A e4 e5 Nf3 Nc6 Nc3 Nf6 Bb5 Bb4
A e4 g6 d4 Bg7 Nc3 d6
A e4 d6 d4 Nf6 Nc3 g6 Be3 Bg7 Qd2
A e4 e5 Nc3 Nf6 Bc4 Nc6
A e4 e5 Bc4 Nf6 d3
A d4 d5 c4 c6 Nf3 Nf6 Nc3 dxc4
B e4 e5 Qh5 Nc6 Bc4 g6
A d4 d5 c4 dxc4 Nf3 Nf6 e3 e6
A d4 Nf6 c4 c5 d5 e6 Nc3 exd5 cxd5 d6
C e4 Nc6 d4
A b3 e5 Bb2 Nc6
A d4 Nf6 c4 g6 Nc3 Bg7 e4 d6 Nf3 O-O Be2 e5
A e4 Nf6 e5 Nd5 d4 d6
A d4 e6 c4 Nf6
B d4 e5 dxe5 Nc6 Nf3 Qe7 Bf4
C e4 b6 d4
A d4 f5 g3 Nf6 Bg2 g6
A e4 e5 Nf3 Nf6 Nxe5 d6
A d4 Nf6 c4 e6 Nc3 Bb4 e3 O-O
A d4 d5 c4 c6 Nf3 Nf6 Nc3 e6
B e4 e5 d4 exd4 Qxd4 Nc6
A g3 d5 Bg2 e5
B e4 e5 Nf3 d5 exd5
A e4 e5 Nf3 Nc6 Nc3 Bb4
B d4 d5 e4 dxe4 Nc3 Nf6
C b4 e5
A d4 d5 Nc3 Nf6 Bf4 e6
C d4 d6 e4
A d4 Nf6 Bg5 e6
A d4 Nf6 c4 g6 Nc3 d5
A Nf3 d5 g3 c5 Bg2 Nc6 O-O e5 d3
C g4 d5
B e4 e5 d4 exd4 c3 d5
C Nc3 d5
A d4 Nf6 c4 d6 Nc3 e5
A d4 d5 c4 e6 Nc3 c5
A Nf3 d5 c4 e6
A d4 Nf6 c4 e6 g3 d5 Bg2 Be7
A d4 Nf6 c4 e6 Nf3 b6
A d4 d5 Bf4 Nf6 e3 c5
A d4 Nf6 Nf3 e6 Bg5
C c3 d5
A d4 d5 Nc3 Nf6 Bg5
A d4 Nf6 c4 c5 d5 b5
A d4 Nf6 c4 e6 Nf3 Bb4+
C a3 d5
C e4 g6 d4 Bg7 Nc3 c5 d5
C h4 d5
C f3 e5
C a4 d5
A d4 Nf6 Nf3 e6 e3 d5 Bd3
C Nh3 d5
C Na3 e5
C e4 f6 d4
D d4 d5 e3 Nf6 Bd3 e6 f4 c5 c3
C d4 c5 d5 Nf6 Nc3 Ne4 Nxe4
C d4 g6 c4 Bg7 Nc3 c5 d5
C e4 Nh6 d4""".splitlines()
EXTRA = """14 A Nf3 Nf6 g3 g6 Bg2 Bg7
25 A b3 d5 Bb2 Nf6
36 A g3 Nf6 Bg2 g6
1 A e4 c5 Nf3 Nc6 d4 cxd4 Nxd4 g6
1 A e4 c5 Nf3 g6 d4 cxd4 Nxd4 Bg7
1 A e4 c5 Nf3 e6 d4 cxd4 Nxd4 Nc6
1 A e4 c5 Nf3 d6 d4 cxd4 Nxd4 Nf6 Nc3 Nc6 Bg5 e6 Qd2 Be7
1 A e4 c5 Nf3 d6 d4 cxd4 Nxd4 Nf6 Nc3 e6
1 A e4 c5 c3 Nf6
1 A e4 c5 Nc3 Nc6 g3 g6
1 A e4 c5 Nf3 Nc6 Bb5 g6
1 A e4 c5 Nf3 d6 Bb5+ Bd7
1 A e4 c5 Nf3 Nc6 d4 cxd4 Nxd4 e5
1 A e4 c5 Nf3 d6 d4 cxd4 Nxd4 Nf6 Nc3 Nc6 Be2 e5
1 A e4 c5 Nc3 Nc6 f4 g6 Nf3 Bg7
1 A e4 c5 Nf3 Nc6 d4 cxd4 Nxd4 g6 c4 Bg7
1 A e4 c5 Nf3 e6 d4 cxd4 Nxd4 a6 Bd3 d6 O-O b6
2 A e4 e6 d4 d5 exd5 exd5
2 A e4 e6 d4 d5 Nd2 c5
2 A e4 e6 d4 d5 Nc3 dxe4 Nxe4 Nd7
2 A e4 e6 d4 d5 Nc3 Nf6 Bg5 Be7
2 A e4 e6 Nf3 d5 Nc3 Nf6
2 A e4 e6 d3 d5 Nd2 Nf6 Ngf3
2 B e4 e6 d4 d5 e5 c5 c3 Nc6 Nf3 Qb6 Bd3 cxd4 cxd4 Bd7
2 B e4 e6 d4 d5 c4 dxe4
3 A d4 d5 Nf3 Nf6 e3 e6 Bd3 c5 b3 Nc6 Bb2
3 A d4 d5 Nf3 Nf6 e3 e6 Bd3 c5 c3 Nc6 Nbd2
3 A d4 Nf6 Nf3 g6 Nc3 d5 Bf4 Bg7
3 A d4 d5 c4 Nc6 Nf3 Bg4
4 A e4 e5 Nf3 Nc6 Bc4 Nf6 d3 Bc5
4 A e4 e5 Nf3 Nc6 Bc4 Bc5 b4 Bxb4 c3 Ba5
4 A e4 e5 Nf3 Nc6 d4 exd4 Bc4 Nf6
4 A e4 e5 Nf3 Nc6 Bc4 Be7
4 B e4 e5 Nf3 Nc6 Bc4 Nf6 Ng5 Bc5 Bxf7+
4 B e4 e5 Nf3 Nc6 Bc4 Bc5 Bxf7+ Kxf7
4 B e4 e5 Nf3 Nc6 Bc4 Nd4 Nxd4
4 B e4 e5 Nf3 Nc6 Bc4 f5 d4
4 B e4 e5 Nf3 Nc6 Bc4 Nf6 d4 exd4 O-O Nxe4 Nc3 Nxc3
5 A e4 c6 d4 d5 e5 Bf5 Nf3 e6 Be2
5 A e4 c6 d4 d5 e5 Bf5 h4 h5
5 A e4 c6 d4 d5 e5 Bf5 g4 Bg6
5 A e4 c6 d4 d5 exd5 cxd5 Bd3 Nc6
5 A e4 c6 d4 d5 exd5 cxd5 c4 Nf6
5 A e4 c6 Nc3 d5 Nf3 Bg4
5 A e4 c6 d4 d5 f3 e6
5 A e4 c6 d4 d5 Nc3 dxe4 Nxe4 Nf6 Nxf6+ exf6
5 A e4 c6 d4 d5 Nc3 dxe4 Nxe4 Nd7
5 B e4 c6 Bc4 d5
5 B e4 c6 d4 d5 Nc3 dxe4 Bc4 Nf6
5 B e4 c6 d4 d5 Nc3 dxe4 Nxe4 Nf6 Ng5 Bf5
6 A e4 d5 exd5 Qxd5 Nc3 Qd6
6 A e4 d5 exd5 Qxd5 Nc3 Qd8
6 A e4 d5 exd5 Nf6 d4 Nxd5
7 A d4 d5 c4 e6 Nc3 Nf6 Nf3 Be7 Bf4 O-O
7 A d4 d5 c4 e6 Nc3 Nf6 cxd5 exd5 Bg5
7 A d4 d5 c4 e6 Nc3 Nf6 Bg5 Be7 e3 O-O Nf3 h6 Bh4 b6
7 A d4 d5 c4 e6 Nc3 Nf6 Bg5 Be7 e3 O-O Nf3 h6 Bh4 Ne4
7 A d4 d5 c4 e6 Nc3 Nf6 Bg5 Nbd7 e3 c6 Nf3 Qa5
7 A d4 d5 c4 e6 Nc3 Nf6 Nf3 Bb4
7 A d4 d5 c4 e6 Nc3 Nf6 Nf3 c5 cxd5 Nxd5
7 B d4 d5 c4 Bf5 cxd5
8 A c4 c5 Nc3 Nc6 g3 g6
8 A c4 Nf6 Nc3 e6
8 A c4 e6 Nc3 d5 d4 Nf6
8 A c4 e5 Nc3 Nc6 g3 g6 Bg2 Bg7 e4
9 A e4 e5 Nf3 Nc6 Bb5 a6 Ba4 Nf6 O-O Nxe4
9 A e4 e5 Nf3 Nc6 Bb5 a6 Bxc6 dxc6
9 A e4 e5 Nf3 Nc6 Bb5 d6 d4
9 A e4 e5 Nf3 Nc6 Bb5 f5 Nc3
9 A e4 e5 Nf3 Nc6 Bb5 a6 Ba4 Nf6 O-O b5 Bb3 Bb7
9 A e4 e5 Nf3 Nc6 Bb5 Bc5 c3
9 B e4 e5 Nf3 Nc6 Bb5 Nf6 O-O Ne7 Re1
10 A e4 e5 Nf3 Nc6 d4 exd4 Nxd4 Nf6 Nxc6 bxc6 e5 Qe7
10 A e4 e5 Nf3 Nc6 d4 exd4 Nxd4 Nf6 Nc3 Bb4
10 A e4 e5 Nf3 Nc6 d4 exd4 c3 d5
11 B d4 Nf6 c4 e5 dxe5 Ne4 a3
12 A e4 e5 Nf3 d6 d4 exd4 Nxd4 Nf6
12 A e4 d6 d4 Nf6 Nc3 Nbd7 Nf3 e5
13 B e4 e5 f4 exf4 Nf3 g5 h4 g4 Ne5 Nf6
15 B e4 e5 Nf3 Nc6 Nc3 Nf6 Nxe5 Nxe5
15 B e4 e5 Nf3 Nc6 Nc3 Nf6 d4 exd4 Nd5 Be7
17 A e4 d6 d4 Nf6 Nc3 g6 f4 Bg7 Nf3
17 A e4 d6 d4 Nf6 Nc3 g6 Nf3 Bg7 Be2
17 A e4 d6 d4 Nf6 Nc3 c6 Nf3
17 A e4 d6 d4 Nf6 Nc3 g6 f3 Bg7
20 A d4 d5 c4 c6 cxd5 cxd5
20 A d4 d5 c4 c6 Nf3 Nf6 Nc3 a6
21 B e4 e5 Qf3 Nc6
22 B d4 d5 c4 dxc4 e3 e5
23 A d4 Nf6 c4 c5 d5 e5
23 A d4 c5 d5 Nf6
26 A d4 Nf6 c4 g6 Nc3 Bg7 e4 d6 f3 O-O
26 A d4 Nf6 c4 g6 Nc3 Bg7 e4 d6 f4 O-O
26 A d4 Nf6 c4 g6 Nf3 Bg7 g3 O-O Bg2 d6
26 A d4 Nf6 c4 g6 Nc3 Bg7 e4 d6 h3 O-O
26 A d4 Nf6 c4 g6 Nc3 Bg7 e4 d6 Be2 O-O Bg5
26 A d4 Nf6 c4 g6 Nc3 Bg7 e4 d6 Nf3 O-O Be2 e5 d5
26 A d4 Nf6 c4 g6 Nc3 Bg7 e4 d6 Nf3 O-O Be2 e5 Be3
31 A d4 f5 g3 Nf6 Bg2 e6 Nf3 d5 O-O c6
32 B e4 e5 Nf3 Nf6 Nxe5 d6 Nxf7 Kxf7
33 A d4 Nf6 c4 e6 Nc3 Bb4 Qc2 O-O
33 A d4 Nf6 c4 e6 Nc3 Bb4 a3 Bxc3+
33 A d4 Nf6 c4 e6 Nc3 Bb4 Bg5 h6
33 A d4 Nf6 c4 e6 Nc3 Bb4 Qb3 c5
34 A d4 d5 c4 c6 Nf3 Nf6 Nc3 e6 e3 Nbd7 Bd3 dxc4 Bxc4 b5
34 A d4 d5 c4 c6 Nf3 Nf6 Nc3 e6 Bg5 dxc4
34 A d4 d5 c4 c6 Nf3 Nf6 Nc3 e6 Bg5 h6
37 B e4 e5 Nf3 Nc6 c3 d5
43 B d4 e6 c4 b6 e4
44 A d4 Nf6 c4 g6 g3 d5 Bg2
47 B e4 e5 d4 exd4 c3 dxc3 Bc4 cxb2 Bxb2 d5
52 A d4 Nf6 c4 e6 g3 d5 Bg2 dxc4
56 C e4 f5 exf5
60 C e4 g5 d4
64 B d4 Nf6 c4 Nc6 Nf3
65 C d4 Nf6 f3 d5
66 C d4 e6 c4 Bb4+ Nc3
68 C e4 e5 Nf3 f6 Nxe5 fxe5 Qh5+
70 C d4 c5 d5 Nf6 Nc3 e6 e4 exd5 e5
71 C d4 g6 c4 Bg7 Nc3 c5 d5 Bxc3+ bxc3
4 B e4 e5 Nf3 Nc6 Bc4 Nf6 Ng5 d5 exd5 Na5
32 B e4 e5 Nf3 Nf6 Nxe5 Nc6 Nxc6 dxc6 d3
18 B e4 e5 Nc3 Nf6 f4 d5
21 B e4 e5 Qh5 Nc6
21 C e4 e5 Ke2 Nf6
21 B e4 e5 Nf3 f6 Nxe5
1 B e4 c5 d4 cxd4 c3 Nf6
1 B e4 c5 Bc4 e6
1 B e4 c5 b4 cxb4
7 B d4 d5 c4 e5 dxe5 d4 Nf3
11 B d4 Nf6 c4 e5 dxe5 Ng4 Nf3
54 B e4 e5 Nf3 f5 Nxe5
30 C f4 d5
34 C e3 d5
52 C d3 d5
55 C e4 a6 d4
65 C h3 d5
72 C f3 e5 g4 Qh4#
1 A e4 c5 Nf3 d6 d4 cxd4 Nxd4 Nf6 Nc3 g6
1 A e4 c5 Nf3 Nc6 d4 cxd4 Nxd4 Nf6 Nc3 e5
1 A e4 c5 Nf3 e6 d4 cxd4 Nxd4 a6
2 A e4 e6 d4 d5 Nc3 Bb4
5 A e4 c6 d4 d5 e5 Bf5
9 A e4 e5 Nf3 Nc6 Bb5 Nf6
9 A e4 e5 Nf3 Nc6 Bb5 a6 Ba4 Nf6 O-O Be7 Re1 b5 Bb3 O-O c3 d5""".splitlines()
MASK = (1 << 64)-1


def mix(x):
    x = (x+0x9e3779b97f4a7c15) & MASK
    x = ((x ^ (x >> 30))*0xbf58476d1ce4e5b9) & MASK
    x = ((x ^ (x >> 27))*0x94d049bb133111eb) & MASK
    return x ^ (x >> 31)


def key(b):
    rights = sum(1 << i for i, ch in enumerate("KQkq") if ch in b.castling_xfen())
    h = mix(1024+rights*2+b.turn)
    for s, p in b.piece_map().items():
        h ^= mix((p.piece_type+8*(not p.color))*64+s)
    if b.has_legal_en_passant():
        h ^= mix(1100+b.ep_square)
    return h


def generate():
    entries = set()

    def record(b, m, i, role):
        assert m in b.legal_moves
        entries.add((key(b), i, role, m.from_square, m.to_square))

    assert len(LINES) == 72
    for line in [f"{i} {v}" for i, v in enumerate(LINES, 1)]+EXTRA:
        family, role, *moves = line.split()
        b = chess.Board()
        for j, san in enumerate(moves):
            m = b.parse_san(san)
            if role == "A" or j == len(moves)-1:
                record(b, m, int(family), role)
            b.push(m)
    start = chess.Board()
    for first in start.legal_moves:
        b = start.copy()
        b.push(first)
        for reply in b.legal_moves:
            c = b.copy()
            c.push(reply)
            position = key(c)
            if any(row[0] == position for row in entries):
                continue
            for u in ("e2e4", "d2d4", "g1f3", "b1c3"):
                move = chess.Move.from_uci(u)
                if move in c.legal_moves and not c.is_attacked_by(False, move.to_square):
                    record(c, move, 72, "C")
                    break
    header = """// Generated by tests/openings.py. Each row stores a legal continuation.
#pragma once
#include "CAPPosition.hpp"
namespace cap {
struct BookEntry { uint64_t key; unsigned char family; char role; unsigned char from,to; };
inline constexpr BookEntry book[]={
"""
    for h, f, r, a, z in sorted(entries):
        header += f"    {{0x{h:016x}ULL,{f},'{r}',{a},{z}}},\n"
    header += """};
inline const BookEntry* lookup(uint64_t h) {
    return std::lower_bound(std::begin(book),std::end(book),h,
        [](const BookEntry& e,uint64_t k){return e.key<k;});
}
} // namespace cap
"""
    (Path(__file__).resolve().parents[1]/"ChessAssistantPro/CAPOpeningBook.hpp").write_text(header, encoding="ascii")


if __name__ == "__main__":
    generate()
