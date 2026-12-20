"""Convert trusted human PGNs to compact, local BulletDB study records."""
import argparse,io,random,zipfile,re
from pathlib import Path
import chess.pgn

def records(text):
    f=io.StringIO(text)
    while (g:=chess.pgn.read_game(f)) is not None:
        h=g.headers
        if g.errors or 'FEN' in h or h.get('Variant','Standard')!='Standard':continue
        if any(h.get(c+'Type','human').lower()!='human' or re.search(r'\b(bot|engine|computer|stockfish|maia|bulletdb|arasan)\b',h.get(c,''),re.I) or h.get(c+'Title')=='BOT' or h.get(c,'?')=='?' for c in ('White','Black')):continue
        if any(k in h for k in ['ArasanSetting','Engine']):continue
        tc=re.fullmatch(r'(\d+)(?:\+(\d+))?',h.get('TimeControl',''))
        if not tc or not 0<int(tc[1])+40*int(tc[2] or 0)<180:continue
        result={'1-0':'W','0-1':'B','1/2-1/2':'D'}.get(h.get('Result'))
        moves=[m.uci() for m in g.mainline_moves()]
        if result and 8<=len(moves)<=400 and '0000' not in moves:yield result+' '+' '.join(moves)

if __name__=='__main__':
    arg=argparse.ArgumentParser(description=__doc__)
    arg.add_argument('source',type=Path);arg.add_argument('output',type=Path)
    arg.add_argument('--human-only',required=True,action='store_true',help='I checked these are unaided human games')
    arg.add_argument('--sample',type=int,default=0)
    args=arg.parse_args()
    games={}
    def add(line):
        games.setdefault(line[2:],line)
    if args.source.suffix=='.zip':
        rng=random.Random(813)
        with zipfile.ZipFile(args.source) as z:
            files=[n for n in z.namelist() if n.endswith('.pgn')]
            rng.shuffle(files)
            for name in files:
                blocks=z.read(name).decode('utf8','replace').split('[Event "')[1:]
                rng.shuffle(blocks)
                for block in blocks[:12] if args.sample else blocks:
                    for row in records('[Event "'+block):add(row)
                if args.sample and len(games)>=args.sample:break
    else:
        for row in records(args.source.read_text(encoding='utf-8-sig')):add(row)
    rows=list(games.values())[:args.sample or None]
    if not rows:raise SystemExit('No eligible games')
    args.output.write_bytes(('\n'.join(rows)+'\n').encode('ascii'))
    print(len(rows),sum(row.count(' ') for row in rows))
