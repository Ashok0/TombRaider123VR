import subprocess,sys,re,collections,concurrent.futures as cf,os
sys.argv=['x','none'];src=open('build/either-hand/run.py').read().split('jobs=')[0];exec(src)
T='back_hop_test body_parity_selftest climbing_reach_test collection_hooks_selftest crate_face_collision_test ground_queue_test jump_arms_selftest nov27_port_integration_test quest_camera_test roll_body_selftest stick_turn_centering_test torso_reach_integration_test tracking_selftest transition_hands_selftest selftest physics_selftest flare_throw_test body_transition_dummy'.split()[:-1]
def go(a):
    n,t=a
    p=subprocess.Popen(['cmd','/c','build\\either-hand\\tests.cmd',t,'build\\either-hand\\'+n,n],stdout=subprocess.PIPE,stderr=subprocess.STDOUT)
    try: o=p.communicate(timeout=70)[0].decode(errors='replace');rc=p.returncode
    except subprocess.TimeoutExpired: subprocess.run(['taskkill','/F','/T','/PID',str(p.pid)],capture_output=True);return a,'TIMEOUT',''
    L=[l for l in o.splitlines() if re.search('error|FAIL|PASS|passed|failed',l)]
    return a,rc,(L[0] if L else o.splitlines()[-1])[:170]
R={}
with cf.ThreadPoolExecutor(8) as ex:
    for a,rc,l in ex.map(go,[(n,t) for t in T for n in ('old','new')]): R[a]=(rc,l)
for t in T: print(t,'SAME' if R['old',t]==R['new',t] else 'DIFF',R['old',t],'' if R['old',t]==R['new',t] else R['new',t])
