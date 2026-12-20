"""Stream Bullet20, validating moves before writing compact training records."""
import os,sys,struct,zipfile,re,hashlib,json,collections,math,subprocess
from pathlib import Path
import chess
SHA='8AFA3791CDBA50B87185AA310C343F70E6B836C8DF503D0D15A8AE661ACDEDB6'
TOKEN=re.compile(rb'\b(?:[0-9]+\.{1,3}\s*)?([Oa-hKQRBN][a-h1-8xO\-=QRBN]*[+#]?)(?:\s*\{\[%clk (\d+):(\d+):([\d.]+)\]\})?(?=\s|$)')
def init(path,names):
 global archive,players
 archive=zipfile.ZipFile(path);players=names
def parse(name):
 out=bytearray();stats=collections.Counter()
 for block in archive.read(name).split(b'[Event "')[1:]:
  stats['games']+=1
  header,_,body=block.partition(b'\n\n')
  tags=dict(re.findall(rb'\[(\w+) "([^"]*)"\]',header))
  if tags.get(b'Rated',b'').lower() in (b'false',b'0',b'no'):stats['unrated']+=1;continue
  if b'Rated' not in tags:stats['unknownRated']+=1
  if b'FEN' in tags:stats['setup']+=1;continue
  if any(tags.get(c+b'Title')==b'BOT' or tags.get(c+b'Type',b'human').lower()!=b'human' or
         re.search(rb'(?i)\b(?:bot|engine|computer|stockfish|maia|bulletdb)\b', tags.get(c,b'')) for c in (b'White',b'Black')):
   stats['excluded']+=1;continue
  b=chess.Board();moves=bytearray()
  ids=[];elos=[]
  for side in (b'White',b'Black'):
   ids.append(players.get(tags[side].lower(),len(players)))
   val=tags.get(side+b'Elo',b'')
   elos.append(int(val) if val.isdigit() and 0<int(val)<5000 else 0)
  try:
   for san,h,m,s in TOKEN.findall(body):
    move=b.parse_san(san.decode())
    band=3
    if h:
     secs=int(h)*3600+int(m)*60+float(s)
     band=0 if secs>45 else 1 if secs>=15 else 2
    moves.extend(struct.pack('<HB',move.from_square+64*move.to_square+4096*(move.promotion or 0),band))
    b.push(move)
   if not moves or (b'CurrentPosition' in tags and b.board_fen()!=tags[b'CurrentPosition'].decode().split()[0]):
    raise ValueError()
  except ValueError:stats['invalid']+=1;continue
  n=len(moves)//3
  out.extend(struct.pack('<HBBHH',n,*ids,*elos));out.extend(moves)
  stats['plies']+=n;stats['accepted']+=1
  for k in range(2):
   if elos[k]:stats[str(ids[k])]+=(n+1-k)//2
 return out,stats
def ingest(path,d):
 with open(path,'rb') as f:
  if hashlib.file_digest(f,'sha256').hexdigest().upper()!=SHA:raise ValueError('ZIP hash mismatch')
 with zipfile.ZipFile(path) as z:files=[x for x in z.namelist() if x.endswith('.pgn')]
 names=sorted({x.split('/')[0].lower() for x in files});assert len(names)==20
 from multiprocessing import Pool
 totals=collections.Counter()
 with Pool(4,init,(path,{s.encode():i for i,s in enumerate(names)})) as pool, (d/'moves.tmp').open('wb') as f:
  for i,(buf,stats) in enumerate(pool.imap(parse,files)):
   f.write(buf);totals.update(stats)
   if i%100==0:print(i,totals['games'],totals['invalid'],flush=True)
 assert totals['games']==253494
 (d/'moves.tmp').replace(d/'moves.dat')
 (d/'stats.json').write_text(json.dumps(dict(players=names,counts=totals),indent=2))
 print(totals)
import chess.polyglot
def mine(d):
 counts=json.loads((d/'stats.json').read_text())['counts']
 n=len(json.loads((d/'stats.json').read_text())['players'])
 avg=sum(counts[str(i)] for i in range(n))/n
 weights=[avg/counts[str(i)] for i in range(n)]+[1.]
 (d/'params').write_bytes(struct.pack(f'<781Q{n+1}f',*chess.polyglot.POLYGLOT_RANDOM_ARRAY,*weights))
 src=Path(__file__).resolve().with_name('bullet_mine.cpp')
 cmd=['cl','/nologo','/O2','/EHsc','/std:c++20',str(src),'/Fe:mine.exe'] if os.name=='nt' else ['c++','-O3','-std=c++20',str(src),'-o','mine']
 subprocess.run(cmd,cwd=d,check=True)
 subprocess.run([str((d/('mine.exe' if os.name=='nt' else 'mine')).resolve())],cwd=d,check=True)
 import zlib
 buf=bytearray((d/'db.tmp').read_bytes());assert len(buf)<=35000000
 struct.pack_into('<I',buf,12,zlib.crc32(buf))
 (d/'bullet_db.bin').write_bytes(buf)
 print(struct.unpack_from('<4s15I',buf))
def profiles(d):
 src=Path(__file__).resolve().with_name("bullet_profiles.cpp")
 exe=(d/("profiles.exe" if os.name=="nt" else "profiles")).resolve()
 cmd=["cl","/nologo","/O2","/EHsc","/std:c++20",str(src),"/Fe:"+str(exe)] if os.name=="nt" else ["c++","-O3","-std=c++20",str(src),"-o",str(exe)]
 subprocess.run(cmd,cwd=d,check=True)
 subprocess.run([str(exe),str(d/"moves.dat"),str(d/"BulletProfiles.inc"),str(len(json.loads((d/"stats.json").read_text())["players"]))],check=True)

if __name__=='__main__':
 path,d=map(Path,sys.argv[1:3]);d.mkdir(exist_ok=True,parents=True)
 ingest(path,d)
 mine(d)
 profiles(d)
