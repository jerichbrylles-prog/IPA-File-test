"""Fetch standard Bullet games for the top three high-volume accounts, or build study samples."""
import argparse
import json
import random
import re
import time
import zipfile
from pathlib import Path

import requests
from bullet_human import records


def rank(x):
    n = sum(x[k+'_count'] for k in ('win', 'draw', 'loss'))
    # Add 100 draws for shrinkage, then five rating points per percentage point.
    return x['score'] + 500*((x['win_count']+.5*x['draw_count']+50)/(n+100)-.5)


def fetch(folder):
    session = requests.Session()
    session.headers['User-Agent'] = 'BulletArchiveResearch/1.0 (personal chess analysis; contact: https://github.com/jerichbrylles-prog)'

    def get(url):
        for i in range(5):
            try:
                response = session.get(url, timeout=55)
                response.raise_for_status()
                return response.json()
            except requests.RequestException:
                if i == 4:
                    raise
                time.sleep(5*2**i)

    root = 'https://api.chess.com/pub/'
    leaders = folder/'leaders.json'
    if not leaders.exists():
        leaders.write_text(json.dumps(get(root+'leaderboards')['live_bullet']))
    rows = [x for x in json.loads(leaders.read_text())
            if sum(x[k+'_count'] for k in ('win', 'draw', 'loss')) >= 10000]
    names = [x['username'] for x in sorted(rows, key=rank, reverse=True)[:3]]
    if len(names) != 3:
        raise ValueError('Insufficient players')
    (folder/'selected.json').write_text(json.dumps(names))
    for user in names:
        if not re.fullmatch('[a-zA-Z0-9_-]+', user):
            raise ValueError(user)
        player = root+'player/'+user.lower()
        if get(player)['status'] not in ('premium', 'basic', 'staff', 'mod', 'moderator'):
            raise ValueError('Unavailable player')
        stats = get(player+'/stats')['chess_bullet']
        (folder/(user+'.stats')).write_text(json.dumps(stats))
        path = folder/user
        path.mkdir(exist_ok=True)
        index = path/'index.json'
        if not index.exists():
            index.write_text(json.dumps(get(player+'/games/archives')['archives']))
        for url in reversed(json.loads(index.read_text())):
            if not re.fullmatch(re.escape(player)+r'/games/\d{4}/\d{2}', url):
                raise ValueError(url)
            target = path/(url[-7:].replace('/', '-')+'.zip')
            if target.exists():
                continue
            games = [g for g in get(url)['games'] if g['rules']=='chess' and g['time_class']=='bullet']
            tmp = target.with_suffix('.tmp')
            with zipfile.ZipFile(tmp, 'w', zipfile.ZIP_DEFLATED, compresslevel=2) as z:
                z.writestr('games.pgn', ''.join(g['pgn'].strip()+'\n\n' for g in games))
                z.writestr('ids.json', json.dumps([(g['url'],g['end_time']) for g in games]))
            tmp.replace(target)


def sample(folder, old):
    rng = random.Random(2319)
    validation = (old/'validation.txt').read_bytes()
    study = (old/'study.txt').read_text().splitlines()
    seen = {s[2:] for s in study+validation.decode().splitlines() if s}
    players = json.loads((folder/'selected.json').read_text())
    with zipfile.ZipFile(folder/'additional.zip') as z:
        for user in players:
            games = []
            for name in z.namelist():
                if name.startswith(user.lower()+'/'):
                    games.extend(z.read(name).split(b'[Event "')[1:])
            rng.shuffle(games)
            count = 0
            for block in games:
                row = next(records('[Event "'+block.decode('utf8', 'replace')), None)
                if row and row[2:] not in seen:
                    seen.add(row[2:])
                    study.append(row)
                    count += 1
                    if count == 640:
                        break
            if count != 640:
                raise ValueError(user)
    rng.shuffle(study)
    (folder/'study.txt').write_bytes(('\n'.join(study)+'\n').encode('ascii'))
    (folder/'validation.txt').write_bytes(validation)
    print(len(study), 'study games', sum(row.count(' ') for row in study), 'moves')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('folder', type=Path)
    parser.add_argument('--sample-from', type=Path)
    args = parser.parse_args()
    args.folder.mkdir(exist_ok=True, parents=True)
    if args.sample_from:
        sample(args.folder, args.sample_from)
    else:
        fetch(args.folder)
