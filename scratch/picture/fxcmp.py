"""fxcmp.py ORIGINAL OURS [N]: the pools after each update; the first N lines that are not the same"""
import sys
from collections import Counter
def read(p):
    out=[];u=None
    for l in open(p):
        l=l.rstrip('\n'); c=l[:1]
        if c=='U': u=[]; out.append(u); continue
        if c not in 'PILBFSRZTGDK' or u is None: continue
        if c=='R':
            w=l.split(); st,parts,longest,head=int(w[3]),int(w[5]),int(w[6]),int(w[7]); pts=[int(x) for x in w[9:36]]; turn=w[39]
            seen=[]; at=head
            for _ in range(max(parts,0)+1): seen.append(tuple(pts[3*at:3*at+3])); at=at-1 if at else 8
            l=f'R {w[1]} state {st} parts {parts} {longest} {head} points {seen} turn {turn}'
        if c=='G' and ' age ' in l:
            w=l.split(); l=f'G {w[1]} left {int(w[5])+2-int(w[3])} '+' '.join(w[6:])
        if c=='L':
            w=l.split(); w[12]='0'; l=' '.join(w)
        u.append(l)
    return out
a,b=read(sys.argv[1]),read(sys.argv[2]); n=int(sys.argv[3]) if len(sys.argv)>3 else 6
kinds=Counter(); first={}; bad=0
for i in range(min(len(a),len(b))):
    if a[i]==b[i]: continue
    sa,sb=Counter(a[i]),Counter(b[i]); bad+=1
    for l in (sa-sb): kinds['-'+l[0]]+=1; first.setdefault('-'+l[0],[]).append((i+1,l))
    for l in (sb-sa): kinds['+'+l[0]]+=1; first.setdefault('+'+l[0],[]).append((i+1,l))
total=Counter(l[0] for u in a for l in u)
print(sys.argv[1].split('/')[-1],len(a),len(b),'updates;',bad,'not the same;',dict(kinds),'of',dict(total))
for k in sorted(first):
    for i,l in first[k][:n]: print('  ',k[0],i,l[:230])
