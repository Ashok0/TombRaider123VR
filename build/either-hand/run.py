import os,re,shutil,subprocess,sys,collections
B='build/either-hand/'
os.makedirs(B+'new',exist_ok=True)
for d in ('src','tests'): shutil.copytree(d,B+'new/'+d,dirs_exist_ok=True)
os.makedirs(B+'old/src',exist_ok=True)
for n in ('old','new'):
    os.makedirs(B+n+'/tools',exist_ok=True)
    for f in os.listdir('tools'):
        if f.endswith(('.h','.inl')): shutil.copy('tools/'+f,B+n+'/tools')
    # HEAD's own test header names three members the source dropped; stub them so the rest compiles.
    p=B+n+'/src/ControllerBodyAnchor.h';s=open(p,encoding='utf-8').read()
    if 'stepIntent' not in s:
        s=s.replace('struct Heading {bool active=false;','struct Heading {bool sampleAccepted=false;bool active=false;',1)
        s=s.replace('    } heading;' if '    } heading;' in s else '} heading;','} heading;struct {bool moving=false;double last=0;} stepIntent;double moved=0;',1)
        open(p,'w',encoding='utf-8').write(s)
    # full suite that counts failures instead of stopping
    q=B+n+'/tests/locomotion_selftest.cpp';t=open(q,encoding='utf-8').read()
    t=t.replace('void VRSystem::RecenterHead() {','void VRSystem::RecenterHead(bool) {')
    if 'ApplyArmedMenu' not in t: t=t.replace('alignas(16) uint8_t module[8192]','bool g_armedMenuHold=false;template<class P> void ApplyArmedMenu(P&) {}\nalignas(16) uint8_t module[8192]',1)
    open(q,'w',encoding='utf-8').write(t)
    m=re.search(r'void Check\([^)]*\)\s*\{.*?\n?\}',t,re.S);body=m.group(0)
    soft=re.sub(r'(std::)?_?_?(exit|Exit|quick_exit)\(\w+\);','',body)
    assert soft!=body,body
    open(B+n+'/tests/soft_full.cpp','w',encoding='utf-8').write(t.replace(body,soft,1))
jobs={(n,t):None for t in sys.argv[1].split(',') for n in (['new','old'] if t=='soft_full' else ['new'])}
for k in jobs:
    n,t=k;jobs[k]=subprocess.Popen(['cmd','/c','build\\either-hand\\tests.cmd',t,'build\\either-hand\\'+n,n],stdout=open(f'{B}{n}-{t}.log','w'),stderr=subprocess.STDOUT)
R={}
for (n,t),p in jobs.items():
    try: rc=p.wait(timeout=150)
    except subprocess.TimeoutExpired: subprocess.run(['taskkill','/F','/T','/PID',str(p.pid)],capture_output=True);rc='TIMEOUT'
    L=open(f'{B}{n}-{t}.log',errors='replace').read().splitlines()
    F=collections.Counter(l for l in L if l.startswith('FAIL'));R[n,t]=F
    print(n,t,'rc',rc,'kinds',len(F),'|',[l[:170] for l in L if 'error' in l][:4],[l[:150] for l in F][:4] if t!='soft_full' else '',L[-1][:150])
if ('old','soft_full') in R:
    for k in sorted(set(R['old','soft_full'])|set(R['new','soft_full'])):
        a,b=R['old','soft_full'][k],R['new','soft_full'][k]
        if a!=b: print('DIFF old',a,'new',b,k[:170])
