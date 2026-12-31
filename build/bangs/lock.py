from fit import *
import hashlib
from multiprocessing import Pool
def job(a):
    d,f=a
    try:m=TRM(G+f'{d}/ITEM/{f}.TRM')
    except Exception:
        b=open(G+f'{d}/ITEM/{f}.TRM','rb').read();return f'{d}/{f} unparsed {len(b)} {b[:8].hex()} '+b[-24:].hex(' ',4)
    k=(abs(m.p[:,0])>24)&(m.p[:,2]>8)&(m.p[:,1]>-315)&(m.p[:,1]<-250)&(m.w[:,0]>.97)
    hair=m.t==len(m.tex)-1;s=f'{d}/{f} n{len(m.p)} {hashlib.md5(m.p.tobytes()).hexdigest()[:6]}'
    for side in(-1,1):
        q=np.where(k&hair&(side*m.p[:,0]>0))[0]
        if len(q):P=m.p[q];o=P[:,1].argsort()[::-1];s+=f'\n   side {side} n{len(q)} bbox {P.min(0).round()} {P.max(0).round()} low: '+' '.join(str(P[i].round().astype(int).tolist()) for i in o[:14])
    return s
if __name__=='__main__':
    with Pool(8) as p:
        for s in p.map(job,[('1','HEAD_IDLE'),('2','HEAD_RIG'),('3','HEAD_HSC'),('3','LARA_CUT1_HEAD'),('2','LARA_CUT1_HEAD'),('1','PLAYER_1_CUT1_HEAD'),('1','HEAD_MIDAS'),('1','OUTFIT_TRX_GREEK_1_HD'),('1','OUTFIT_TRX_BIKER_1_HD'),('1','OUTFIT_TRX_BIKER_1'),('1','OUTFIT_TRX_RUNNER_1_HD')]):print(s)
