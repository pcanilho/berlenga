# Iterative distribution transfer (Pitie, Kokaram and Dahyot 2005/2007) fitted between the shot's ungraded frame and
# the clip; prints the GDScript constants (rotations, per-axis quantile maps) for the bench's LUT.
import sys,glob,numpy as np
from PIL import Image
def load(f): return np.asarray(Image.open(f).convert('RGB').resize((324,576)),dtype=np.float64)/255
ref=np.concatenate([load(f).reshape(-1,3) for f in sorted(glob.glob(sys.argv[1]+'/r0*.png'))[::50]])
x=np.concatenate([load(f).reshape(-1,3) for f in sys.argv[2:]])
rng=np.random.default_rng(1); P=np.linspace(0,100,9); y=ref
rots=[];src=[];dst=[]
for it in range(6):
    R,_=np.linalg.qr(rng.normal(size=(3,3)))
    xs=x@R; ys=y@R; sq=[];rq=[]
    for k in range(3):
        a=np.percentile(xs[:,k],P); b=np.percentile(ys[:,k],P)
        xs[:,k]=np.interp(xs[:,k],a,b); sq.append(a); rq.append(b)
    x=xs@R.T; rots.append(R); src.append(sq); dst.append(rq)
f=lambda v:'%.5f'%v
print('const IDT_ROT := [%s]'%', '.join('Basis(Vector3(%s), Vector3(%s), Vector3(%s))'%tuple(', '.join(f(v) for v in R[:,c]) for c in range(3)) for R in rots))
for name,arr in [('IDT_SRC',src),('IDT_REF',dst)]:
    print('const %s := [%s]'%(name,', '.join('[%s]'%', '.join('[%s]'%', '.join(f(v) for v in q) for q in it) for it in arr)))
