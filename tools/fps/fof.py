import pickle,sys,os,re
os.chdir(os.path.dirname(os.path.abspath(__file__)))
fn,calls,callers=pickle.load(open('cg.pkl','rb'))
byfile={}
for a,(f,s,e) in fn.items(): byfile.setdefault(f,[]).append((s,e,a))
for arg in sys.argv[1:]:
    f,l=arg.rsplit(':',1); l=int(l); f=os.path.basename(f)
    for s,e,a in byfile.get(f,[]):
        if s<=l<=e: print(arg,a,'callers:',callers.get(a,[])[:6])
