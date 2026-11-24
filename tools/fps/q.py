import pickle,sys,os
os.chdir(os.path.dirname(os.path.abspath(__file__)))
fn,calls,callers=pickle.load(open('cg.pkl','rb'))
def up(n,d=0,maxd=6,seen=set()):
    for c in callers.get(n,[]):
        print('  '*d+c, fn.get(c))
        if d<maxd and c not in seen:
            seen.add(c); up(c,d+1,maxd,seen)
cmd=sys.argv[1]; n=sys.argv[2]
if cmd=='up': up(n,0,int(sys.argv[3]) if len(sys.argv)>3 else 6)
elif cmd=='calls': print(fn.get(n)); [print(' ',c) for c in calls.get(n,[])]
elif cmd=='callers': [print(c,fn.get(c)) for c in callers.get(n,[])]
