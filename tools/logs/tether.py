"""The client's slime tethers, client log against host log. usage: tether.py <host log> <client log>"""
import re,sys
def T(l): h,m,s=l[11:23].split(':'); return int(h)*3600+int(m)*60+float(s)
def F(t): return '%02d:%02d:%05.2f'%(t//3600,t//60%60,t%60)
R=re.compile(r"gbmp-hit: tether (\w+) (change|still|PULL ENDS) state (\d) time left ([-\d.]+) hunter (.*?) \| A (.*?) \| B (.*)")
def P(x):
    m=re.search(r"\(([-\d. ]+)\)",x); return [float(v) for v in m[1].split()] if m else None
def short(x):
    if x.startswith('none'): return 'none'
    g=re.match(r"\w+ '([^']+)' (own|copy)",x); f=' FLY' if 'FLYING' in x else ''
    s=re.search(r'tetherable ([-\d.]+) f908C (\w+) n2D4 (-?\d+) tethers (-?\d+)',x)
    return (g[1] if g else 'world')+f+(' [%s %s %s %s]'%s.groups() if s else '')
def lives(p,side):
    cur={};out=[]
    for l in open(p,encoding='utf-8',errors='ignore'):
        m=R.search(l)
        if not m:
            e=re.search(r'gbmp-hit: tether (\w+) ended by (.*)',l)
            if e and e[1] in cur: cur[e[1]].append((T(l),'END',e[2].strip()))
            continue
        if not re.search(r"' "+side,m[5]) and m[5]!='-': continue
        t=T(l);k=m[1]
        if k not in cur or t-cur[k][-1][0]>1.5: cur[k]=[];out.append((k,cur[k]))
        pa,pb=P(m[6]),P(m[7]); d=sum((a-b)**2 for a,b in zip(pa,pb))**.5 if pa and pb else -1
        cur[k].append((t,m[2],int(m[3]),float(m[4]),short(m[6]),short(m[7]),d))
        if m[3]=='0': cur.pop(k)
    return out
if __name__=='__main__':
    h=lives(sys.argv[1],'copy'); c=lives(sys.argv[2],'own')
    def summ(ev):
        r=[e for e in ev if e[1]!='END']; p=[e for e in r if e[2]==3]
        tgt=sorted({x.split(' [')[0] for e in r for x in(e[4],e[5]) if x!='none' and not x.startswith('world') and 'FLY' not in x})
        return r[0][0],tgt,(p[0][0],p[-1][0],p[0][6],p[-1][6]) if p else None,max((e[2] for e in r),default=0)
    H=[(summ(e),e) for _,e in h if any(x[1]!='END' for x in e)]
    for _,e in c:
        if not any(x[1]!='END' for x in e): continue
        a,t,p,s=summ(e)
        if not t: continue
        m=[x for x in H if -.4<x[0][0]-a<.8]
        q=m[0][0] if m else None
        fmt=lambda z:'no pull' if not z else 'pull %.1fs %.0f->%.0f'%(z[1]-z[0],z[2],z[3])
        print(F(a),','.join(t).ljust(22),'client',fmt(p).ljust(22),'| host',('MISSING' if not q else (','.join(q[1])or'world').ljust(20)+fmt(q[2])))
