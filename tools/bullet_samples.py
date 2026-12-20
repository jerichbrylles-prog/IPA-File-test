"""Split archived human Bullet records without duplicating prior study games."""
import argparse
import random
from pathlib import Path
import zipfile

from bullet_human import records


def split(archive_paths, prior, output):
    rng = random.Random(85319)
    seen = {row[2:] for path in prior for row in path.read_text(encoding="ascii").splitlines()}
    train, test = [], []
    players = set()
    for source in archive_paths:
        with zipfile.ZipFile(source) as archive:
            files = [p for p in archive.namelist() if p.endswith(".pgn")]
            for player in sorted({p.split("/")[0] for p in files}):
                if player.casefold() in players:
                    raise ValueError("Repeated player folder")
                players.add(player.casefold())
                games = []
                for path in files:
                    if path.startswith(player + "/"):
                        games.extend(archive.read(path).split(b'[Event "')[1:])
                rng.shuffle(games)
                rows = []
                for game in games:
                    row = next(records('[Event "' + game.decode("utf8", "replace")), None)
                    if not row or row[2:] in seen:
                        continue
                    seen.add(row[2:])
                    rows.append(row)
                    if len(rows) == 1100:
                        break
                if len(rows) != 1100:
                    raise ValueError(f"Insufficient distinct human games for {player}")
                test.extend(rows[:80])
                train.extend(rows[80:])
    if not train:
        raise ValueError("No player folders found")
    output.mkdir(parents=True, exist_ok=True)
    for name, data in (("test", test), ("train", train)):
        rng.shuffle(data)
        (output / (name + ".txt")).write_bytes(("\n".join(data) + "\n").encode("ascii"))
        print(name, len(data), "games", sum(row.count(" ") for row in data), "plies")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("study", type=Path)
    parser.add_argument("validation", type=Path)
    parser.add_argument("archives", type=Path, nargs="+")
    args = parser.parse_args()
    split(args.archives, (args.study, args.validation), args.output)
