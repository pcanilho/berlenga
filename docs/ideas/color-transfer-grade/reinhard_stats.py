import sys,glob,numpy as np
from PIL import Image
M=np.array([[0.3811,0.5783,0.0402],[0.1967,0.7244,0.0782],[0.0241,0.1288,0.8444]])
A=np.diag([1/np.sqrt(3),1/np.sqrt(6),1/np.sqrt(2)])@np.array([[1,1,1],[1,1,-2],[1,-1,0]])
def lab(f):
    a=np.asarray(Image.open(f).convert('RGB').resize((324,576)),dtype=np.float64)/255
    a=a.reshape(-1,3)@M.T
    return np.log10(np.maximum(a,1e-4))@A.T
def split(x):
    return [x[x[:,0]>=-1.2], x[x[:,0]<-1.2]]
np.set_printoptions(precision=4,suppress=True)
ref=np.concatenate([lab(f) for f in sorted(glob.glob(sys.argv[1]+'/r0*.png'))[::50]])
src=np.concatenate([lab(f) for f in sys.argv[2:]])
for n,x in [('REF',ref),('SRC',src)]:
    for k,s in enumerate(split(x)):
        print(n,k,'n %.2f'%(len(s)/len(x)),'mean',s.mean(0),'std',s.std(0))
