# call-graph index over ReXGlue generated code
import re,glob,pickle,sys,os
G='D:/DEV/GB360_MP_recompilation_ReXGlue/work/gbmp/generated/default'
fn={}  # addr -> (file, start, end)
calls={} # addr -> list of callee names
cur=None
for f in sorted(glob.glob(G+'/gbmp_recomp.*.cpp')):
    for i,l in enumerate(open(f,encoding='utf-8',errors='replace')):
        m=re.match(r'DEFINE_REX_FUNC\((sub_[0-9A-F]+)\)',l)
        if m:
            cur=m.group(1); fn[cur]=[os.path.basename(f),i+1,i+1]; calls[cur]=[]
            continue
        if cur:
            fn[cur][2]=i+1
            for c in re.findall(r'\b(sub_[0-9A-F]+|__imp__\w+)\(ctx, base\)',l):
                calls[cur].append(c)
callers={}
for a,cs in calls.items():
    for c in set(cs): callers.setdefault(c,[]).append(a)
pickle.dump((fn,calls,callers),open(os.path.join(os.path.dirname(os.path.abspath(__file__)),'cg.pkl'),'wb'))
print(len(fn))
