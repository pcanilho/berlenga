#!/usr/bin/env python3
# This file is part of Berlenga. SPDX-License-Identifier: MPL-2.0
# Lists the stage, size and hash of every module in a MESA_SPIRV_DUMP_PATH folder, in creation order (pipelines
# appear as chit, ahit, [call] ... rgen, miss runs). Usage: classify.py DUMP_DIR
import os,struct,sys,json,hashlib
EM={5313:'rgen',5314:'rint',5315:'rahit',5316:'rchit',5317:'rmiss',5318:'rcall',5:'comp'}
def info(p):
    d=open(p,'rb').read(); w=struct.unpack(f'<{len(d)//4}I',d); i=5; st=None; name=''
    while i<len(w):
        op=w[i]&0xffff; n=w[i]>>16
        if op==15:
            st=EM.get(w[i+1]); break
        if n==0: break
        i+=n
    return st,len(d),hashlib.md5(d).hexdigest()[:10]
v=sys.argv[1]
fs=sorted(os.listdir(v),key=lambda f:int(f.split('-')[1].split('.')[0]))
seq=[]
for f in fs:
    st,sz,h=info(os.path.join(v,f))
    if st: seq.append((st,f,sz,h))
for s in seq: print(*s)
