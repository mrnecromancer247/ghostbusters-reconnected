"""Thief relics: beam hits of the client's hunter on carriers, seen by the client / counted by the host.
usage: relic_beam.py <host log> <client log>   (both run with --gbmp.hit_log=true)"""
import re,sys
from collections import Counter
def T(l): h,m,s=l[11:23].split(':'); return int(h)*3600+int(m)*60+float(s)
def F(t): return '%02d:%02d:%05.2f'%(t//3600,t//60%60,t%60)
H=re.compile(r"hits by own (\d+) \((-?[\d.]+)\) by copy (\d+) \((-?[\d.]+)\)")
def load(p):
    hits=[];sh=[];rel=[];beam=[];go=[]
    for l in open(p,encoding='utf-8',errors='ignore'):
        if 'gbmp-shot: beam of' in l:
            m=re.search(r'on (\w+): the client counts ([\d.]+), here ([\d.]+), added ([\d.]+) so far; hit points left (-?[\d.]+)',l)
            beam.append((T(l),m[1],*map(float,m.groups()[1:]))); continue
        if 'gbmp-relic' not in l: continue
        t=T(l)
        if ' let go, stolen' in l:
            m=re.search(r"relic \w+ '(\w+)'.*stolen (\d).*held by (\w+) '(\w+)' \w+ hp (-?[\d.]+)/(\d+)",l)
            if m: go.append((t,m[1],int(m[2]),m[3],m[4],float(m[5]),int(m[6])))
            continue
        m=re.search(r"crawler (\w+) '(\w+)'",l)
        if m and 'SHATTERS' in l: sh.append((t,m[2])); continue
        h=H.search(l)
        if m and ' hurt ' in l:
            k=re.search(r'type (\w+) kind (\w+)',l); hits.append((t,m[2],float(h[2]),float(h[4]),k[1]+'/'+k[2])); continue
        r=re.search(r"relic \w+ '(\w+)' \w+ (.*?)state (\d)",l)
        if r:
            k=re.search(r"held by (\w+) '(\w+)' \w+ hp (-?[\d.]+)/(\d+)",l)
            rel.append((t,r[1],int(r[3]),k and k[1],k and k[2],k and float(k[3])))
            if k and h: hits.append((t,k[2],float(h[2]),float(h[4]),'held'))
    return hits,sh,rel,beam,go
h0,s0,r0,b0,g0=load(sys.argv[1]); h1,s1,r1,b1,g1=load(sys.argv[2])
start={}; last={}
print('carries (host log): damage by the client\'s beam as the client saw it / as the host dealt it')
for e in sorted([(x[0],0,x) for x in r0]+[(x[0],1,x) for x in g0],key=lambda e:e[:2]):
    t,k,x=e
    if k==0:
        if x[3] and x[1] not in start: start[x[1]]=(t,x[3],x[4],x[5])
        continue
    if x[1] not in start: continue
    a,obj,name,hp=start.pop(x[1])
    c=sum(v[2] for v in h1 if v[1]==name and a+.05<=v[0]<=t+.1 and v[4] in('0/70','held'))
    h=sum(v[3] for v in h0 if v[1]==name and a-.01<=v[0]<=t+.02 and v[4] in('0/70','held'))
    o=sum(v[2] for v in h0 if v[1]==name and a-.01<=v[0]<=t+.02 and v[4] in('0/70','held'))
    ad=[b for b in b0 if b[1]==obj and a<=b[0]<=t+.1]
    print(F(a),'%5.1fs'%(t-a),name.ljust(10),'hp %6.1f -> %6.1f'%(hp,x[5]),'client beam %5.1f/%5.1f'%(c,h),'host beam %5.1f'%o,'added' if ad else '     ','STOLEN' if x[2] else 'dropped')
print('beam corrections logged:',len(b0)); 
for b in b0[:25]: print(' ',F(b[0]),b[1],'client %.1f host %.1f added %.1f hp left %.1f'%b[2:])
bad=[b for b in b0 if b[3]+b[4]>b[2]+2.0]
print('more dealt than the client saw:',len(bad), [(F(b[0]),b[2],round(b[3]+b[4],1)) for b in bad[:8]])
print('crawlers shattered host/client:',len(s0),len(s1))
