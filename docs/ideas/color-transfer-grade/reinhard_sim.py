import sys,numpy as np
from PIL import Image
M=np.array([[0.3811,0.5783,0.0402],[0.1967,0.7244,0.0782],[0.0241,0.1288,0.8444]])
Mi=np.array([[4.4679,-3.5873,0.1193],[-1.2186,2.3809,-0.1624],[0.0497,-0.2439,1.2045]])
A=np.diag([1/np.sqrt(3),1/np.sqrt(6),1/np.sqrt(2)])@np.array([[1,1,1],[1,1,-2],[1,-1,0]])
Ai=np.linalg.inv(A)
def grade(img,SM,SS,RM,RS):
    a=np.asarray(img.convert('RGB'),dtype=np.float64)/255; sh=a.shape
    q=np.log10(np.maximum(a.reshape(-1,3)@M.T,1e-4))@A.T
    acc=0; ws=0
    for k in range(2):
        d=(q-SM[k])/SS[k]; w=np.exp(-0.5*(d*d).sum(1))[:,None]+1e-12
        acc=acc+w*((q-SM[k])*(RS[k]/SS[k])+RM[k]); ws=ws+w
    o=(10**((acc/ws)@Ai.T))@Mi.T
    return Image.fromarray((np.clip(o,0,1)*255).reshape(sh).astype(np.uint8))
RM=[np.array([-0.5754,-0.0398,-0.0185]),np.array([-2.6072,0.1073,-0.0304])]
RS=[np.array([0.2785,0.0564,0.0087]),np.array([1.3493,0.1535,0.022])]
OLD=([np.array([-0.7974,0.0323,0.0057]),np.array([-2.2642,0.0585,-0.0063])],[np.array([0.2163,0.0312,0.0046]),np.array([0.8173,0.0994,0.0105])])
NEW=([np.array([-0.6772,0.0264,-0.0002]),np.array([-2.2128,0.165,-0.011])],[np.array([0.2802,0.048,0.0056]),np.array([0.7312,0.1792,0.0131])])
src=Image.open(sys.argv[1]).resize((324,576))
outs=[]
for n,(SM,SS) in [('old',OLD),('new',NEW)]:
    g=grade(src,SM,SS,RM,RS); outs.append(g)
    a=np.asarray(g).astype(int); r=a[100:400,0:200].reshape(-1,3); m=(r[:,1]>150)&(r[:,1]>r[:,0]*1.6)
    print(n,'neon',round(m.mean(),3),[a[r0:r1].mean(axis=(0,1)).round().astype(int).tolist() for r0,r1 in [(0,250),(280,360),(360,450),(450,576)]])
o=Image.new('RGB',(324*3+16,576),(244,245,240))
for i,im in enumerate([Image.open(sys.argv[2]).convert('RGB').resize((324,576))]+outs): o.paste(im,(i*332,0))
o.save(sys.argv[3])
