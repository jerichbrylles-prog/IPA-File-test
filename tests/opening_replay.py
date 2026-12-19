"""Run the offline opening replay with a compiled opening_replay library."""
from functools import lru_cache
from pathlib import Path
import ctypes as ct
import os
import sys

os.environ["OPENBLAS_NUM_THREADS"]="1"
os.environ["MKL_NUM_THREADS"]="1"
import numpy as np
from maia_mil import infer_tokens

ptr=ct.POINTER(ct.c_float)

@lru_cache(maxsize=1024)
def predict(tokens,a,b):
    return infer_tokens(np.frombuffer(tokens,np.float32).reshape(1,64,96),a,b)

@ct.CFUNCTYPE(ct.c_int,ptr,ct.c_int,ct.c_int,ptr,ptr)
def infer(tokens,a,b,moves,value):
    try:
        p,v=predict(ct.string_at(tokens,6144*4),a,b)
        np.ctypeslib.as_array(moves,(4352,))[:]=p
        np.ctypeslib.as_array(value,(3,))[:]=v
        return 1
    except Exception:
        import traceback
        traceback.print_exc()
        return 0

if __name__=="__main__":
    lib=ct.CDLL(str(Path(sys.argv[1]).resolve()))
    lib.openingReplay.argtypes=[type(infer),ct.c_int]
    result=lib.openingReplay(infer, int(sys.argv[2]))
    print(predict.cache_info())
    sys.exit(result)
