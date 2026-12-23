"""look.py PREFIX N[,N]: ours, theirs and where they differ (never commit any of it)"""
import cv2,numpy as np,sys
p=sys.argv[1]
for n in sys.argv[2].split(','):
    a=cv2.imread(f'{p}_{n}_ours.ppm'); b=cv2.imread(f'{p}_{n}_theirs.ppm')
    d=np.where((a!=b).any(axis=2),255,0).astype(np.uint8); d=cv2.cvtColor(d,cv2.COLOR_GRAY2BGR)
    m=np.where(d>0,b,b//4)
    cv2.imwrite(f'{p}_{n}.png',np.vstack([np.hstack([a,b]),np.hstack([d,m])]))
