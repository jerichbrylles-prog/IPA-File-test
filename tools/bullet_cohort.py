"""Add exactly three new public Bullet archives to the original 20-player corpus."""
import argparse
import collections
import hashlib
import json
import multiprocessing
import re
import zipfile
from pathlib import Path

import build_bullet_db as db


def ingest(archive, names, target):
    with zipfile.ZipFile(archive) as source:
        files = [p for p in source.namelist() if p.endswith('.pgn')]
    counts = collections.Counter()
    with multiprocessing.Pool(4, db.init, (archive, names)) as pool, target.open('wb') as out:
        for i, (buf, stats) in enumerate(pool.imap(db.parse, files)):
            out.write(buf)
            counts.update(stats)
            if i % 150 == 0:
                print(target.name, i, counts['games'], flush=True)
    return counts


def original(source, folder, players):
    with source.open('rb') as f:
        if hashlib.file_digest(f, 'sha256').hexdigest().upper() != db.SHA:
            raise ValueError('Wrong baseline archive')
    with zipfile.ZipFile(source) as z:
        names = sorted({p.split('/')[0].lower() for p in z.namelist() if p.endswith('.pgn')})
        links = set()
        for p in z.namelist():
            if p.endswith('.pgn'):
                links.update(re.findall(rb'(?m)^\[Link "([^"]+)"', z.read(p)))
    if len(links) != 253494 or len(set(names + players)) != 23:
        raise ValueError(('Expected 20 + 3 distinct players', len(links)))
    names.extend(players)
    (folder/'baseline.links').write_bytes(b'\n'.join(sorted(links)))
    counts = ingest(source, {u.encode(): i for i, u in enumerate(names)}, folder/'base.dat')
    (folder/'base.json').write_text(json.dumps(dict(players=names, counts=counts)))


def merge(folder, players):
    base = json.loads((folder/'base.json').read_text())
    if base['players'][-3:] != players:
        raise ValueError('Player order changed')
    links = set((folder/'baseline.links').read_bytes().splitlines())
    seen = set()
    totals = {}
    with zipfile.ZipFile(folder/'Bullet3.zip', 'w', zipfile.ZIP_DEFLATED) as z, \
         zipfile.ZipFile(folder/'additional.zip', 'w', zipfile.ZIP_DEFLATED) as extra:
        for user in players:
            path = folder/user
            months = json.loads((path/'index.json').read_text())
            count = 0
            for url in months:
                month = url[-7:].replace('/', '-')
                with zipfile.ZipFile(path/(month+'.zip')) as src:
                    ids = json.loads(src.read('ids.json'))
                    blocks = re.split(rb'(?m)(?=^\[Event ")', src.read('games.pgn'))[1:]
                if len(blocks) != len(ids):
                    raise ValueError(url)
                new = []
                for (game_id, _), block in zip(ids, blocks):
                    link = re.search(rb'(?m)^\[Link "([^"]+)"', block)[1]
                    if game_id in seen or link in links:
                        continue
                    links.add(link)
                    seen.add(game_id)
                    new.append(block)
                count += len(blocks)
                name = user+'/'+month+'.pgn'
                if blocks:
                    z.writestr(name, b''.join(blocks))
                if new:
                    extra.writestr(name, b''.join(new))
            totals[user] = [len(months), count]
    print(totals, 'additional unique', len(seen), flush=True)
    counts = ingest(folder/'additional.zip', {u.encode(): i for i, u in enumerate(base['players'])},
                    folder/'extra.dat')
    counts.update(base['counts'])
    with (folder/'moves.dat').open('wb') as out:
        for file in ['base.dat', 'extra.dat']:
            out.write((folder/file).read_bytes())
    (folder/'stats.json').write_text(json.dumps(dict(players=base['players'], counts=counts,
                                                     archive=totals), indent=2))
    db.mine(folder)
    db.profiles(folder)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('folder', type=Path)
    parser.add_argument('--base', type=Path)
    args = parser.parse_args()
    users = [u.lower() for u in json.loads((args.folder/'selected.json').read_text())]
    if len(users) != 3:
        raise ValueError('Three players required')
    if args.base:
        original(args.base, args.folder, users)
    else:
        merge(args.folder, users)
