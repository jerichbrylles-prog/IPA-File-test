"""Offline E198 accounting from aggregate (epd,uci,cnt) data.

Run python tests/observed_moves.py observations.csv [replay.csv].
A missing observations file is created from the two local backups, one at
a time. Temporary uncompressed copies require about 5.6 GB of free space.
Neither the counts nor the backups are part of the package.
"""
import csv
import gzip
import shutil
import sqlite3
import sys
import tempfile
from collections import defaultdict
from contextlib import closing
from pathlib import Path

import chess


def extract(path, rows):
    layout = Path(__file__).resolve().parents[1] / "ChessAssistantPro/layout"
    files = sorted(layout.rglob("*_db.sqlite.gz"))
    if len(files) != 2:
        raise FileNotFoundError("Expected the local blitz and bullet backups")
    with tempfile.TemporaryDirectory(dir=path.parent) as scratch:
        output = Path(scratch) / "observations.csv"
        with output.open("w", newline="") as out:
            w = csv.writer(out)
            w.writerow(["source", "position", "uci", "count"])
            for f in files:
                with tempfile.TemporaryDirectory() as work:
                    db = Path(work) / "moves.db"
                    with gzip.open(f, "rb") as z, db.open("wb") as h:
                        shutil.copyfileobj(z, h, 4194304)
                    with closing(sqlite3.connect(db.as_uri()+"?mode=ro&immutable=1",uri=True)) as con:
                        for r in rows:
                            if r["elo"] != "2200":
                                continue
                            b = chess.Board(r["FEN"])
                            for m,n in con.execute("select uci,cnt from moves where epd=?", (b.epd(),)):
                                if n<=0 or b.parse_uci(m) not in b.legal_moves:
                                    raise ValueError((r["position"], m, n))
                                w.writerow([f.stem,r["position"],m,n])
        output.replace(path)


def evaluate(path, replay):
    with replay.open() as f:
        rows = list(csv.DictReader(f))
    if not path.exists():
        extract(path,rows)
    # Transposed positions share the same observations. Count each EPD once.
    db = defaultdict(dict)
    names = {r["position"]:chess.Board(r["FEN"]).epd() for r in rows}
    with path.open() as f:
        for row in csv.DictReader(f):
            key = (row["source"],names[row["position"]])
            move,n = row["uci"],int(row["count"])
            if n<=0 or db[key].setdefault(move,n)!=n:
                raise ValueError("Inconsistent aggregate")
    print("source,elo,epds,observations,raw_hits,candidate_hits,rescued,broken,net")
    for src in sorted({k[0] for k in db}):
        for elo in sorted({int(r["elo"]) for r in rows}):
            seen = set()
            total=raw=new=rescued=broken=0
            for r in rows:
                epd = names[r["position"]]
                if int(r["elo"])!=elo or epd in seen or (src,epd) not in db:
                    continue
                seen.add(epd)
                counts = db[src,epd]
                total += sum(counts.values())
                a,b = counts.get(r["raw"],0),counts.get(r["pick"],0)
                raw += a
                new += b
                if r["raw"]!=r["pick"]:
                    rescued += b
                    broken += a
            if rescued-broken!=new-raw:
                raise ValueError("E198 accounting mismatch")
            print(src,elo,len(seen),total,raw,new,rescued,broken,new-raw,sep=",")


if __name__=="__main__":
    evaluate(Path(sys.argv[1]),Path(sys.argv[2]) if len(sys.argv)>2 else Path(__file__).with_name("strength.csv"))
