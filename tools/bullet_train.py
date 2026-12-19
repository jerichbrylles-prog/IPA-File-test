"""Sampled one-ply behavior cloning. No evaluator or engine labels."""
from pathlib import Path
import numpy as np,sys,struct,importlib
import torch
from torch import nn
torch.set_num_threads(3)
def model():
 return nn.Sequential(nn.Linear(897,256),nn.ReLU(),nn.Linear(256,192),nn.ReLU(),nn.Linear(192,4352))
def features(a):
 n=len(a);x=np.zeros((n,897),np.float32)
 i,j=np.nonzero(a[:,:64])
 x[i,j*12+a[i,j]-1]=1
 for k in (64,65):
  i=np.where(a[:,k]<64)[0]
  x[i,768+64*(k-64)+a[i,k].astype(np.int64)]=1
 x[:,896]=a[:,66]*.5
 return torch.from_numpy(x)
def train(d):
 torch.manual_seed(37)
 a=np.fromfile(d/'sample.dat',np.uint8).reshape(-1,72)
 y=torch.from_numpy(a[:,68:].copy().view('<i4').reshape(-1).astype(np.int64))
 weights=np.fromfile(d/'params','<f4',offset=781*8)
 m=model();opt=torch.optim.AdamW(m.parameters(),lr=.002)
 for epoch in range(4):
  loss=0.
  for ids in torch.randperm(len(a)).split(512):
   batch=a[ids.numpy()]
   out=m(features(batch))
   l=nn.functional.cross_entropy(out,y[ids],reduction='none')
   v=(l*torch.from_numpy(weights[batch[:,67]])).mean()
   opt.zero_grad();v.backward();opt.step();loss+=v.item()*len(ids)
  print(len(a),epoch,loss/len(a),flush=True)
 torch.save(m.state_dict(),d/'policy.pt')
class Writer:
 # Windows wheels lack libmilstoragepython. Write the v2 external tensor records.
 def __init__(self,path):
  self.path=path;self.n=0
  Path(path).write_bytes(struct.pack('<II56x',0,2))
 def put(self,x,t):
  raw=x.tobytes()
  with open(self.path,'r+b') as f:
   self.n+=1;f.write(struct.pack('<I',self.n));f.seek(0,2)
   f.write(bytes(-f.tell()%64));pos=f.tell()
   f.write(struct.pack('<IIQQ40x',0xdeadbeef,t,len(raw),pos+64));f.write(raw)
   return pos
 def write_fp16_data(self,x):return self.put(x,1)
 def write_float_data(self,x):return self.put(x,2)
def export(d):
 import coremltools as ct
 loader=importlib.import_module('coremltools.converters.mil.backend.mil.load')
 if loader.BlobWriter is None:loader.BlobWriter=Writer
 m=model();m.load_state_dict(torch.load(d/'policy.pt',weights_only=True));m.eval()
 traced=torch.jit.trace(m,torch.zeros(1,897))
 target=d/'bullet_l5.mlpackage'
 class Saved(Exception):pass
 def package(proto_spec,weights_dir,*args,**kwargs):
  import shutil,uuid,json
  for fn in proto_spec.mlProgram.functions.values():
   for block in fn.block_specializations.values():
    for op in block.operations:
     for v in op.attributes.values():
      if v.HasField('blobFileValue'):
       ref=v.blobFileValue
       ref.fileName=ref.fileName.replace(chr(92),'/')
  folder=target/'Data/com.apple.CoreML'
  folder.mkdir(parents=True,exist_ok=True)
  (folder/'model.mlmodel').write_bytes(proto_spec.SerializeToString())
  shutil.copytree(weights_dir,folder/'weights',dirs_exist_ok=True)
  entries={}
  for name,kind in [('model.mlmodel','Specification'),('weights','Weights')]:
   uid=str(uuid.uuid4()).upper()
   entries[uid]=dict(author='com.apple.CoreML',description='CoreML Model '+kind,name=name,path='com.apple.CoreML/'+name)
  (target/'Manifest.json').write_text(json.dumps(dict(fileFormatVersion='1.0.0',itemInfoEntries=entries,rootModelIdentifier=next(iter(entries)))))
  raise Saved
 create=ct.models.model._create_mlpackage
 try:
  if sys.platform=='win32':ct.models.model._create_mlpackage=package
  ml=ct.convert(traced,inputs=[ct.TensorType(name='board',shape=(1,897),dtype=np.float32)],
   outputs=[ct.TensorType(name='policy',dtype=np.float32)],convert_to='mlprogram',compute_precision=ct.precision.FLOAT16,
   minimum_deployment_target=ct.target.iOS15,skip_model_load=True)
  ml.save(str(target))
 except Saved:pass
 finally:ct.models.model._create_mlpackage=create
 size=sum(f.stat().st_size for f in target.rglob('*') if f.is_file())
 print(size);assert size<=5000000
if __name__=='__main__':
 d=Path(sys.argv[1])
 if '--export' not in sys.argv:train(d)
 export(d)
