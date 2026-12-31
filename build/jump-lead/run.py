# old = HEAD, new = working tree, proof = new tests on old source (new jump checks must fail there)
import os,re,shutil,subprocess,collections,time
R={'123':'C:/dev/TombRaider123VR/','456':'C:/dev/TombRaider456VR/'};J={}
def rw(p,f):
    s=open(p,encoding='utf-8',errors='surrogateescape').read();t=f(s);open(p,'w',encoding='utf-8',errors='surrogateescape').write(t)
def soft(s):
    i=s.index('void Check(');j=s.index('\n}',i);b=s[i:j];n=re.sub(r'(std::)?_?_?(exit|Exit|quick_exit)\(\w+\);','',b);assert b!=n;return s[:i]+n+s[j:]
for g,r in R.items():
    B=r+'build/jump-lead/';T='tests' if g=='123' else 'tools'
    for n in ('new','proof'):
        for d in ('src','tests','tools'):
            s=(B+'old/' if (n=='proof' and d=='src') else r)+d
            if os.path.isdir(s): shutil.copytree(s,B+n+'/'+d,dirs_exist_ok=True,ignore=shutil.ignore_patterns('*.exe','*.obj','*.png','*.dll','__pycache__'))
    rw(B+'proof/src/FirstPerson.cpp',lambda s:s if 'g_bodyJumpTime' in s else s.replace('bool g_jumpPressed = false;','bool g_jumpPressed = false;\ndouble g_bodyJumpTime=-1e9;',1))
    for n in ('old','new','proof'):
        D=B+n+'/'
        if g=='123':
            def anchor(s):
                if 'stepIntent' in s: return s
                s=s.replace('struct Heading {bool active=false;','struct Heading {bool sampleAccepted=false;bool active=false;',1)
                return s.replace('} heading;','} heading;struct {bool moving=false;double last=0;} stepIntent;double moved=0;',1)
            rw(D+'src/ControllerBodyAnchor.h',anchor)
            def main(s):
                s=s.replace('void VRSystem::RecenterHead() {','void VRSystem::RecenterHead(bool) {')
                if 'ApplyArmedMenu' not in s: s=s.replace('alignas(16) uint8_t module[8192]','bool g_armedMenuHold=false;template<class P> void ApplyArmedMenu(P&) {}\nalignas(16) uint8_t module[8192]',1)
                return s
            f=D+'tests/locomotion_selftest.cpp';rw(f,main);shutil.copy(f,D+'tests/soft_full.cpp');rw(D+'tests/soft_full.cpp',soft)
            src=f'{D}tests/soft_full.cpp {D}src/InlineHook.cpp {D}src/Log.cpp build/either-hand/stubs.cpp'
        else:
            f=D+'tools/first_person_tests.cpp';rw(f,lambda s:s if '/*soft*/' in s else soft(s)+'/*soft*/')
            src=f'{f} {D}tools/dynamic_bones_regression.cpp build/crawl-hang-fix/stub.cpp'
        O=B+'out-'+n;os.makedirs(O,exist_ok=True);O=O.replace('/','\\')
        c=f'@call "C:\\Program Files\\Microsoft Visual Studio\\18\\Community\\VC\\Auxiliary\\Build\\vcvars64.bat" >nul 2>nul\n@cl /nologo /std:c++17 /Od /MP2 /Gy /EHsc /DWIN32_LEAN_AND_MEAN /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS /I{D}src /Ithird_party/openvr/headers /I{D}tools {src} /Fe{O}\\t.exe /Fo{O}\\ /link /OPT:REF user32.lib && {O}\\t.exe\n'.replace('C:/dev','C:\\dev')
        open(O+'\\go.cmd','w').write(c)
        J[g,n]=subprocess.Popen(['cmd','/c',O+'\\go.cmd'],cwd=r,stdout=open(O+'\\log.txt','w'),stderr=subprocess.STDOUT)
F={};t0=time.time()
for k,p in J.items():
    try: rc=p.wait(timeout=max(1,170-(time.time()-t0)))
    except subprocess.TimeoutExpired: subprocess.run(['taskkill','/F','/T','/PID',str(p.pid)],capture_output=True);rc='TIMEOUT'
    L=open(R[k[0]]+f'build/jump-lead/out-{k[1]}/log.txt',errors='replace').read().splitlines()
    F[k]=collections.Counter(l for l in L if l.startswith('FAIL'));print(*k,'rc',rc,'kinds',len(F[k]),'total',sum(F[k].values()),[l[:200] for l in L if 'error' in l][:4],L[-1][:120] if L else '')
for g in R:
    for a,b in (('old','new'),('old','proof')):
        for m in sorted(set(F[g,a])|set(F[g,b])):
            if F[g,a][m]!=F[g,b][m]: print(g,b,'old',F[g,a][m],'->',F[g,b][m],m[:150])
