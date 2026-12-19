"""Real, in-corpus cascade and hash checks, independent python-chess legality."""
import ctypes as c, chess,chess.polyglot,sys,struct,collections,random,time,mmap,psutil
from pathlib import Path
import numpy as np
d=Path(sys.argv[1]).resolve()
dll=c.CDLL(str(d/'audit.dll'))
I=c.c_int;V=c.c_void_p;D=c.c_double
dll.run.argtypes=[V,c.c_char_p,I,I,D,I,V,V,V];dll.run.restype=c.c_uint64
dll.valid.argtypes=[V,c.c_size_t];dll.valid.restype=c.c_bool
file=open(d/'bullet_db.bin','rb')
db=mmap.mmap(file.fileno(),0,access=mmap.ACCESS_COPY)
ptr=c.addressof(c.c_char.from_buffer(db))
assert dll.valid(ptr,len(db))
def move(x):return chess.Move(x&63,x>>6&63,(x>>12) or None)
def cases():
 data=(d/'moves.dat').read_bytes();indexes=[];pos=0
 while pos<len(data):
  indexes.append(pos);pos+=8+3*struct.unpack_from('<H',data,pos)[0]
 random.Random(717).shuffle(indexes)
 groups=[[] for _ in range(4)];extra=[]
 for i in indexes:
  n,_,_,white,black=struct.unpack_from('<HBBHH',data,i)
  b=chess.Board();prev=-1;cap=False;seen=set()
  for j in range(n):
   x,t=struct.unpack_from('<HB',data,i+8+3*j)
   m=move(x);e=white if b.turn else black
   group=0 if j==6 else 3 if len(b.piece_map())<=12 else 1 if j>=28 and 1500<=e<=2400 and (b.is_capture(m) or b.is_check()) else 2 if j>=28 and 2500<=e<=3000 else -1
   if group>=0 and group not in seen and len(groups[group])<125 and t<3:
    groups[group].append((b.copy(stack=False),prev,cap,t,e));seen.add(group)
   elif len(extra)<500 and (b.has_pseudo_legal_en_passant() or b.is_castling(m) or (len(extra)<320 and j==17)):
    extra.append((b.copy(stack=False),prev,cap,t,e))
   cap=b.is_capture(m);prev=x;b.push(m)
  if len(extra)==500 and all(len(g)==125 for g in groups):return sum(groups,[])+extra
 raise ValueError([len(g) for g in groups])
a=cases();hits=collections.Counter();timings=[];slow=[];fallback=[];results=(I*3)();ms=D()
def run(b,prev,cap,t,e,logits=0):
 h=dll.run(ptr,b.fen(en_passant='fen').encode(),prev,cap,[60,25,5,-1][t],e,logits,results,c.byref(ms))
 assert h==chess.polyglot.zobrist_hash(b),b.fen()
 assert results[2]==0
 if results[0]:assert move(results[1]) in b.legal_moves
 return results[0]
(d/'cases.txt').write_text('\n'.join(v[0].fen() for v in a[:500])+'\n')
bygroup=[collections.Counter() for _ in range(4)]
for i,v in enumerate(a):
 l=run(*v)
 if i>=500:continue
 bygroup[i//125][l or 5]+=1
 if l:hits[l]+=1;timings.append(ms.value)
 else:fallback.append(v)
print('1000 hashes matched EP',sum(x[0].has_pseudo_legal_en_passant() for x in a),'white',sum(x[0].turn for x in a),'rights',sum(bool(x[0].castling_rights) for x in a),'RSS',psutil.Process().memory_info().peak_wset,flush=True)
print(hits,'fallback',len(fallback),flush=True)
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from bullet_train import torch,model,features
torch.set_num_threads(1)
net=model();net.load_state_dict(torch.load(d/'policy.pt',weights_only=True));net.eval()
with torch.no_grad():
 net(torch.zeros(1,897))
 for v in fallback:
  b,prev,cap,t,e=v
  row=np.zeros((1,68),np.uint8);flip=0 if b.turn else 56
  for sq,p in b.piece_map().items():row[0,sq^flip]=p.piece_type+6*(p.color!=b.turn)
  row[0,64:67]=[move(prev).from_square^flip,move(prev).to_square^flip,t]
  start=time.perf_counter()
  y=net(features(row))
  elapsed=(time.perf_counter()-start)*1000
  assert run(*v,y.data_ptr())==5
  hits[5]+=1;slow.append(ms.value+elapsed)
print(hits,bygroup)
for t in (timings,slow):
 if t:print(len(t),np.mean(t),np.percentile(t,99),max(t))
assert sum(hits.values())==500
db.close()
