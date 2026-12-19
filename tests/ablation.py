"""Run python tests/ablation.py NEW_LIBRARY V20_LIBRARY OUTPUT.csv CACHE_DIR V21_LIBRARY V30_LIBRARY.
Build tests/ablation.cpp with cl /O2 /EHsc /LD /std:c++20 /Fe:replay.dll
or clang++ -O2 -std=c++20 -shared -fPIC tests/ablation.cpp -o replay.so.
Requires python-chess and the dependencies in maia_mil.py.
"""
import csv
import ctypes as ct
import hashlib
import os
from pathlib import Path
import sys

os.environ["OPENBLAS_NUM_THREADS"] = os.environ["MKL_NUM_THREADS"] = "1"
import chess
import numpy as np
from scipy.special import softmax, entr
from maia_mil import infer_tokens

SUITE = {
    "Trap Legal": "e4 e5 Nf3 d6 Bc4 Bg4 Nc3 g6",
    "Quiet Catalan": "d4 Nf6 c4 e6 g3 d5 Bg2 Be7 Nf3 O-O O-O dxc4 Qc2 a6",
    "Opposition": "8/4k3/8/4K3/4P3/8/8/8 w - - 0 40",
    "Comeback": "8/8/8/8/8/2k5/p7/1K6 w - - 0 56",
    "Retreat": "e4 e5 Nf3 Nc6 Bb5 a6 Ba4 Nf6 O-O Be7 Re1 b5 Bb3 d6 c3 O-O h3 Na5",
    "A English": "c4 e5 Nc3 Nf6",
    "A Reti": "Nf3 d5 g3",
    "B Sicilian": "e4 c5 Nf3 d6 d4 cxd4 Nxd4 Nf6 Nc3 a6",
    "B Caro": "e4 c6 d4 d5 Nc3",
    "C French": "e4 e6 d4 d5 e5 c5",
    "C Italian": "e4 e5 Nf3 Nc6 Bc4",
    "D QGD": "d4 d5 c4 e6 Nc3 Nf6 Nf3 Be7",
    "D transposed": "c4 e6 Nc3 d5 d4 Nf6 Nf3 Be7",
    "D London": "d4 d5 Bf4",
    "E Nimzo": "d4 Nf6 c4 e6 Nc3 Bb4",
    "E KID": "d4 Nf6 c4 g6 Nc3 Bg7 e4",
    "Damiano": "e4 e5 Nf3 f6",
    "Quiet IQP": "d4 d5 c4 e6 Nc3 Nf6 Nf3 c5 e3 Nc6 Bd3 cxd4 exd4 dxc4 Bxc4 Be7 O-O O-O",
    "Quiet Carlsbad": "d4 d5 c4 e6 Nc3 Nf6 cxd5 exd5 Bg5 Be7 e3 O-O Bd3 c6 Qc2 Nbd7",
    "Quiet Hedgehog": "c4 c5 Nf3 Nf6 g3 b6 Bg2 Bb7 O-O e6 Nc3 Be7 d4 cxd4 Qxd4 d6 Rd1 a6",
    "Sharp": "e4 e5 Nf3 Nc6 Bc4 Bc5 b4 Bxb4 c3 Ba5 d4 exd4 O-O d3 Qb3 Qf6",
    "Fortress": "7k/8/5K1P/8/2B5/8/8/8 w - - 0 54",
    "Conversion": "6k1/5pp1/4p2p/8/8/2P2N2/5PPP/4R1K1 w - - 0 40",
    "Pawn": "8/2p2k2/1p3p2/3K4/1P3P2/8/2P5/8 w - - 1 36",
    "Knight": "8/2p2k2/1p3p1n/3K4/1P3P2/2N5/2P5/8 b - - 1 36",
    "Bishop": "8/2p2k2/1p3p2/3K3b/1P3P2/2B5/2P5/8 w - - 1 36",
    "Rook": "8/2p2k2/1p3p2/3K3r/1P3P2/2R5/2P5/8 w - - 1 36",
    "Queen": "8/2p2k2/1p3p2/3K3q/1P3P2/2Q5/2P5/8 w - - 1 36",
    "Queen+rook": "r7/2p2k2/1p3p2/3K3q/1P3P2/2Q5/2P5/R7 w - - 1 36",
    "Reflex": "e4 e5 Nf3 Nc6 Bb5 a6 Bxc6 dxc6 Nxe5 Qd4 Nf3 Qxe4+ Qe2 Qxe2+",
    "Recapture": "e4 e5 Nf3 Nc6 Bb5 a6 Bxc6",
    "Blunder": "e4 e5 Nf3 Nc6 Bc4 Nd4 Nxe5 Qg5",
    "Fried Liver": "e4 e5 Nf3 Nc6 Bc4 Nf6 Ng5 d5 exd5",
    "Stafford": "e4 e5 Nf3 Nf6 Nxe5 Nc6 Nxc6 dxc6",
    "Englund": "d4 e5 dxe5 Nc6 Nf3 Qe7",
    "Wayward Queen": "e4 e5 Qh5",
    "Mate two": "4r2k/6pp/7N/3Q4/8/8/8/6K1 w - - 4 32",
    "Stalemate trap": "7k/5Q2/8/8/8/8/Pr6/K7 b - - 0 30",
    "Rescue": "7k/5K2/6Q1/8/8/8/r7/8 b - - 0 50",
    "Anti-stalemate": "7k/5Q2/6K1/8/8/8/8/8 w - - 0 50",
    "Hanging queen": "6k1/5ppp/8/3q4/2P5/8/5PPP/6K1 w - - 0 24",
    "Fork": "3k3r/8/8/4N3/8/8/8/6K1 w - - 0 25",
    "Check evasion": "4k2r/8/8/4N3/8/8/8/6K1 w - - 0 25",
    "Pin": "4k3/4q3/8/8/8/8/8/4R1K1 w - - 0 25",
    "Forced mate": "f3 e5 g4",
}


def position(line):
    if "/" in line:
        b = chess.Board(line)
    else:
        b = chess.Board()
        for san in line.split():
            b.push_san(san)
    assert b.is_valid() and not b.is_game_over(), line
    return b


def index(b, m):
    if m.promotion:
        return 4096 + 32*(m.from_square % 8) + 4*(m.to_square % 8) + 5-m.promotion
    mask = 0 if b.turn else 56
    return 64*(m.from_square ^ mask) + (m.to_square ^ mask)


def run(lib, baseline, output, cache=None):
    for name, line in list(SUITE.items()):
        if name.startswith("Quiet"):
            for j in range(1, 5):
                SUITE[name+str(j)] = " ".join(line.split()[:-j])
    boards = [(name, position(line)) for name, line in SUITE.items()]
    if cache:
        cache.mkdir(parents=True, exist_ok=True)

    memory = {}
    def model(t, a, o):
        if cache:
            key = hashlib.sha256(t.tobytes()+f"{a}/{o}".encode()).hexdigest()
            if key in memory:
                return memory[key]
            path = cache / (key+".npy")
            if path.exists():
                values = np.load(path, allow_pickle=False)
                memory[key] = values[:-3], values[-3:]
                return memory[key]
        p, v = infer_tokens(t, a, o)
        if cache:
            temp = path.with_suffix(f".{os.getpid()}.npy")
            np.save(temp, np.concatenate((p, v)))
            try:
                temp.replace(path)
            except PermissionError:
                if not path.exists():
                    raise
                np.testing.assert_array_equal(np.load(path, allow_pickle=False),np.concatenate((p,v)))
            memory[key] = p, v
        return p, v

    ptr = ct.POINTER(ct.c_float)

    @ct.CFUNCTYPE(ct.c_int, ptr, ct.c_int, ct.c_int, ptr, ptr)
    def callback(t, a, o, p, v):
        try:
            moves, wdl = model(np.ctypeslib.as_array(t, (1, 64, 96)), a, o)
            np.ctypeslib.as_array(p, (4352,))[:] = moves
            np.ctypeslib.as_array(v, (3,))[:] = wdl
            return 1
        except Exception:
            import traceback
            traceback.print_exc()
            return 0

    lib.replay.argtypes = [ct.c_char_p, ct.c_char_p, ct.c_char_p, ct.c_int, type(callback), ct.c_char_p, ct.c_int]
    baseline.replay.argtypes = lib.replay.argtypes
    lib.replay.argtypes = baseline.replay.argtypes+[ct.c_int]
    prior = ct.CDLL(str(Path(sys.argv[5]).resolve()))
    prior.replay.argtypes = lib.replay.argtypes
    v30lib=ct.CDLL(str(Path(sys.argv[6]).resolve()))
    v30lib.replay.argtypes=lib.replay.argtypes
    with open(output, "w", newline="", encoding="utf8") as f:
        w = csv.writer(f)
        w.writerow(("position,side,elo,raw,rawE,rawH,rank,rawP,pick,eco,E,EV,blendP,pickP,H,TV,"
                    "depth,tags,calls,T,loss,maxBonus,family,KL,limit,forced,emergency,risk,safe,flag,anomaly,JS,verdict,FEN,old,rawEV,oldEV,newEV,tilt,fatigue,flow,tiltEV,fatigueEV,flowEV,stressRisk,v21,v21EV,anxietyEV,distractionEV,revengeEV,combinedEV,stressFlags,v30,v30EV,boredomEV,maxStressEV,maxStressMove,W1,KS,HRI,SRS,projection,d11,d12,d13,d14,d15").split(","))
        for name, b in boards:
            memory.clear()
            t = np.zeros((1, 64, 96), dtype=np.float32)
            for s, pc in b.piece_map().items():
                t[0, s if b.turn else s ^ 56, pc.piece_type-1+6*(pc.color != b.turn)::12] = 1
            legal = sorted(b.legal_moves, key=lambda m: index(b, m))
            for elo in (800, 1200, 1400, 1600, 1800, 2000, 2200, 2400, 2600, 2800, 3200):
                logits, wdl = model(t, elo, elo)
                p = softmax(np.array([logits[index(b, m)] for m in legal], dtype=float))
                order = np.argsort(-p, kind="stable").tolist()
                v = softmax(wdl)
                buf = ct.create_string_buffer(1024)
                before = previous = None
                if name in ("Damiano", "Blunder", "Forced mate"):
                    history = b.copy()
                    history.pop()
                    previous = history.fen().encode()
                    history.pop()
                    before = history.fen().encode()
                def play(engine, *args):
                    if not engine.replay(before,previous,b.fen().encode(),elo,callback,buf,len(buf),*args):
                        raise ValueError((name, elo, args))
                    return buf.value.decode().split(",")

                def value(move):
                    child = b.copy()
                    child.push_uci(move)
                    if child.is_checkmate():
                        return 1.
                    if child.legal_moves.count()==1:
                        forced = child.copy()
                        forced.push(next(iter(child.legal_moves)))
                        if forced.is_stalemate():
                            return .5
                    if child.is_game_over():
                        return .5
                    tokens = np.zeros_like(t)
                    for sq, piece in child.piece_map().items():
                        col = piece.piece_type-1+6*(piece.color != child.turn)
                        tokens[0, sq if child.turn else sq ^ 56, col::12] = 1
                    v1 = softmax(model(tokens, elo, elo)[1])
                    return float(v1[0]+.5*v1[1])

                old = play(baseline)[0]
                v21 = play(prior,0)[0]
                v30 = play(v30lib,0)[0]
                def live(mode):
                    data=play(lib,mode)
                    return data[:-5], data[-5:]
                fields, metrics = live(0)
                domains=[abs(float(metrics[-1])-float(live(k)[1][-1])) for k in range(11,16)]
                stress = [live(k)[0] for k in range(1,10)] if elo>=1400 else [fields]*9
                m = b.parse_uci(fields[0])
                i = legal.index(m)
                child = b.copy()
                child.push(m)
                # A conservative review flag, not a claim of human equivalence.
                offer = (b.piece_type_at(m.from_square) in (2, 3, 4, 5)
                         and not b.is_capture(m) and child.is_attacked_by(child.turn, m.to_square)
                         and not child.is_attacked_by(b.turn, m.to_square))
                verdict = ("REVIEW offer" if offer else "REVIEW divergence" if float(fields[7]) > .4
                           else "REVIEW spike" if name.startswith("Quiet") and float(fields[5]) >= .99
                           else "PASS gate")
                if name.startswith("Quiet"):
                    assert "BRILL" not in fields[9]
                row = [name, "w" if b.turn else "b", elo, legal[order[0]].uci(),
                       round(float(v[2]+.5*v[1]), 4), round(entr(p).sum(), 4),
                       order.index(i)+1, round(p[i], 4), *fields, verdict, b.fen(),old,
                       value(legal[order[0]].uci()),value(old),value(m.uci()),
                       *(x[0] for x in stress[:3]),*(value(x[0]) for x in stress[:3]),
                       max(int(x[-5]) for x in stress),v21,value(v21),
                       *(value(x[0]) for x in stress[3:7]),sum(int(x[-3]) for x in stress),
                       v30,value(v30),value(stress[7][0]),value(stress[8][0]),stress[8][0],*metrics,*domains]
                w.writerow(row)
                f.flush()
                print(*row[:-1], flush=True)


if __name__ == "__main__":
    run(ct.CDLL(str(Path(sys.argv[1]).resolve())),ct.CDLL(str(Path(sys.argv[2]).resolve())),
        sys.argv[3],Path(sys.argv[4]) if len(sys.argv)>4 else None)
    from strength import verify
    verify(sys.argv[3])
