#!/usr/bin/env python3
# compare.py <preview.png> <qemu.png> [ymax=425]: pixel-by-pixel diff of a host preview against a QEMU frame.
# Rows >= ymax hold the page dots, which the lockscreen (not the face) draws, so they are excluded. Needs pillow + numpy.
import sys
from PIL import Image
import numpy as np
a=np.asarray(Image.open(sys.argv[1]).convert('RGB')).astype(int); b=np.asarray(Image.open(sys.argv[2]).convert('RGB')).astype(int)
print(a.shape,b.shape)
d=np.abs(a-b).max(axis=2); ymax=int(sys.argv[3]) if len(sys.argv)>3 else 425
m=np.zeros(d.shape,bool); m[:ymax]=True
n=int((d[m]>0).sum()); print("rows<%d: differing px %d / %d, max delta %d, mean %.4f"%(ymax,n,m.sum(),d[m].max(),d[m].mean()))
print("all rows: differing px %d max %d"%((d>0).sum(),d.max()))
ys,xs=np.nonzero(d); 
if len(ys): print("diff bbox y %d-%d x %d-%d"%(ys.min(),ys.max(),xs.min(),xs.max()))
