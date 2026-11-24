import pickle,sys,os,re
here=os.path.dirname(os.path.abspath(__file__))
fn,calls,callers=pickle.load(open(here+'/cg.pkl','rb'))
G='D:/DEV/GB360_MP_recompilation_ReXGlue/work/gbmp/generated/default/'
for n in sys.argv[1:]:
    f,s,e=fn[n]; L=open(G+f,encoding='utf-8',errors='replace').read().split('\n')[s-1:e]
    print('=====',n,f,s,'callers',callers.get(n,[])[:8])
    for l in L:
        t=l.strip()
        if t.startswith('// ') or t.startswith('loc_') or '__imp__' in t: print('  ',t.replace('// ',''))
