from pathlib import Path
import sys,struct
import numpy as np
import torch
from coremltools.proto import Model_pb2
d=Path(sys.argv[1])
root=d/'bullet_l5.mlpackage/Data/com.apple.CoreML'
model=Model_pb2.Model.FromString((root/'model.mlmodel').read_bytes())
print(model.specificationVersion,model.description)
blob=(root/'weights/weight.bin').read_bytes()
weights=torch.load(d/'policy.pt',weights_only=True)
matched=set()
for op in model.mlProgram.functions['main'].block_specializations['CoreML5'].operations:
 print(op.type,end=' ')
 if op.type!='const':continue
 v=op.attributes['val']
 if not v.HasField('blobFileValue'):continue
 ref=v.blobFileValue
 assert ref.fileName=='@model_path/weights/weight.bin',ref.fileName
 magic,kind,size,start=struct.unpack_from('<IIQQ',blob,ref.offset)
 assert magic==0xdeadbeef and kind==1 and start==ref.offset+64
 raw=blob[start:start+size]
 for k,t in weights.items():
  if t.half().numpy().tobytes()==raw:matched.add(k)
print(matched)
assert len(matched)==6
