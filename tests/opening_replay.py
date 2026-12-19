"""Run the offline opening replay with a compiled opening_replay library."""
from functools import lru_cache
from pathlib import Path
import ctypes as ct
import hashlib
import os
import sys

os.environ["OPENBLAS_NUM_THREADS"]="1"
os.environ["MKL_NUM_THREADS"]="1"
import numpy as np
from maia_mil import infer_tokens

ptr=ct.POINTER(ct.c_float)

@lru_cache(maxsize=1024)
def predict(tokens,a,b):
    cache=os.environ.get("CAP_REPLAY_CACHE")
    if cache:
        path=Path(cache)/(hashlib.sha256(tokens+f"{a}/{b}".encode()).hexdigest()+".npy")
        if path.exists():
            data=np.load(path,allow_pickle=False)
            return data[:-3],data[-3:]
    p,v=infer_tokens(np.frombuffer(tokens,np.float32).reshape(1,64,96),a,b)
    if cache:
        temp=path.with_suffix(f".{os.getpid()}.npy")
        np.save(temp,np.concatenate((p,v)))
        try:
            temp.rename(path)
        except FileExistsError:
            np.testing.assert_array_equal(np.load(path,allow_pickle=False),np.concatenate((p,v)))
            temp.unlink()
    return p,v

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

def session(args):
    path,length,games,seed=args
    lib=ct.CDLL(path)
    lib.openingReplay.argtypes=[type(infer),ct.c_int,ct.c_int,ct.c_int,ct.POINTER(ct.c_int)]
    counts=(ct.c_int*9)()
    code=lib.openingReplay(infer,length,games,seed,counts)
    if code:
        raise RuntimeError(code)
    return list(counts)


if __name__=="__main__":
    from multiprocessing import Pool
    from functools import reduce
    workers=int(sys.argv[3]) if len(sys.argv)>3 else 1
    assert 100%workers==0
    length=int(sys.argv[2])
    with Pool(workers) as pool:
        results=pool.map(session,[(str(Path(sys.argv[1]).resolve()),length,100//workers,i+1) for i in range(workers)])
    done,repeats,emergency,flags,plies,calls,_,forced,outliers=map(sum,zip(*results))
    styles=reduce(int.__or__,(r[6] for r in results))
    print("sessions",workers,"games",100,"terminal",done,"repeats",repeats,"emergencies",emergency,
          "flags",flags,"plies",plies,"calls",calls,"styles",styles.bit_count(),"unavoidable",forced,"outliers",outliers)
    sys.exit(int(bool(repeats or emergency or outliers or flags or styles!=4095 or (length>=200 and done!=100))))
