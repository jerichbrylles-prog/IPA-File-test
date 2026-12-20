"""Check the move annotations from bullet_recognition against python-chess."""
from itertools import zip_longest
from pathlib import Path
import sys

import chess


def labels(path):
    with Path(path).open(encoding="ascii") as games:
        for row in games:
            board = chess.Board()
            for uci in row.split()[1:]:
                move = board.parse_uci(uci)
                enemy = not board.turn
                checked = board.is_check()
                attacked = board.is_attacked_by(enemy, move.from_square)
                ending = board.occupied.bit_count() <= 12
                board.push(move)
                targets = board.attacks_mask(move.to_square) & board.occupied_co[enemy] & ~board.pawns
                defense = checked or (attacked and not board.is_attacked_by(enemy, move.to_square))
                yield (board.is_checkmate(), targets.bit_count() >= 2, defense, ending)


def verify(games, trace):
    matches = [0] * 4
    errors = [0] * 4
    count = 0
    with Path(trace).open(encoding="ascii") as codes:
        for expected, got in zip_longest(labels(games), codes):
            if expected is None or got is None or len(got.strip()) != 4:
                raise ValueError("Incomplete or misaligned position log")
            count += 1
            for i, yes in enumerate(expected):
                matches[i] += yes
                errors[i] += str(int(yes)) != got[i]
    print(count, "plies. Mate, direct fork, defense, ending positives", matches, "errors", errors)
    if any(errors) or not all(matches):
        raise ValueError("Move annotation check failed")


if __name__ == "__main__":
    verify(*sys.argv[1:])
