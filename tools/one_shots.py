# Draws the one-shots in assets/one-shots. Needs numpy and scipy: python3 one_shots.py <folder>
import numpy as np, scipy.signal as sg, scipy.io.wavfile as wf, os, sys, struct
SR=44100; OS=4; R=SR*OS
def T(s): return np.arange(int(s*R))/R
def env(t,d,hold=0): return np.exp(-np.maximum(0,t-hold)/d)
def filt(x,k,f,o=2): return sg.sosfilt(sg.butter(o,np.array(f)/(R/2),k,output='sos'),x,axis=0)
def clip(x,g,bias=0): return (np.tanh(x*g+bias)-np.tanh(bias))/np.tanh(g)
def hard(x,g): y=np.clip(x*g,-1.4,1.4); return (y-y**3/(3*1.96))/.933
def white(n,seed): return np.random.default_rng(seed).standard_normal(n)*.5
def sweep(t,f1,f0,d,f2=0,d2=.004): return np.sin(2*np.pi*np.cumsum(f0+(f1-f0)*np.exp(-t/d)+f2*np.exp(-t/d2))/R)
def down(x): return sg.resample_poly(x,1,OS,axis=0)
def fin(x,peak=-.5,fade=.012):
    x=down(x);x=sg.sosfilt(sg.butter(1,14/(SR/2),'high',output='sos'),x,axis=0)
    a=np.abs(x).max(axis=1) if x.ndim>1 else abs(x);k=np.nonzero(a>a.max()*10**(-62/20))[0][-1]+1;x=x[:k]
    n=min(len(x)//3,int(fade*SR));w=np.ones(len(x));w[-n:]=np.cos(np.linspace(0,np.pi/2,n))**2
    x=x*(w[:,None] if x.ndim>1 else w);return x*10**(peak/20)/abs(x).max()
# ---------- drums
def kick(f1,f0,fall,dec,hold,click,cf,drive,snap=600,seed=1,length=.6,mid=0):
    t=T(length);b=sweep(t,f1,f0,fall,snap)*env(t,dec,hold)
    if mid: b+=mid*np.sin(2*np.pi*np.cumsum(f0*2.02+(f1*1.4-f0*2.02)*np.exp(-t/(fall*1.2)))/R)*env(t,dec*.45,hold*.5)
    b=hard(b,drive)
    c=filt(white(len(t),seed),'bandpass',cf)*env(t,.0035)
    b=b+click*c/abs(c).max()
    return fin(hard(b,1.15))
def snare(f,bd,nlo,nhi,nd,tail,crack,drive,seed,length=.45,ring=0,late=0):
    t=T(length);b=(sweep(t,f*1.9,f,.012)+.6*sweep(t,f*3.1,f*1.72,.008))*env(t,bd)
    n=filt(white(len(t),seed),'bandpass',[nlo,nhi]);n/=n.std()*3
    n=n*(env(t,nd)+tail*env(t,nd*4))
    c=filt(white(len(t),seed+7),'highpass',2500);c=c/abs(c).max()*env(t,.0022)
    y=.62*b+1.15*n+crack*c
    if ring: y+=ring*np.sin(2*np.pi*f*5.43*t)*env(t,.05)
    return fin(hard(y,drive))
def clap(lo,hi,d,gaps,seed,drive,length=.4):
    t=T(length);n=filt(white(len(t),seed),'bandpass',[lo,hi]);n/=n.std()*3;e=np.zeros(len(t))
    for i,g in enumerate(gaps): e=np.maximum(e,np.where(t>=g,np.exp(-np.maximum(0,t-g)/(d if i==len(gaps)-1 else .0045)),0)*(1 if i==len(gaps)-1 else .8))
    return fin(hard(n*e,drive))
def hat(base,d,hp,noise,bite,seed,length=.12,drive=1.6,peak2=None,ratios=(1,1.342,1.2312,1.6532,1.9523,2.1523)):
    t=T(length);m=sum(sg.square(2*np.pi*base*r*t+i) for i,r in enumerate(ratios))/6
    m=filt(m,'bandpass',[hp*.8,19000]);m/=m.std()*3
    n=filt(white(len(t),seed),'highpass',hp);n/=n.std()*3
    y=((1-noise)*m+noise*n)*env(t,d);y+=bite*n*env(t,.0014)*1.6
    if peak2: y+=.7*filt(y,'bandpass',[peak2*.85,peak2*1.15])
    y=hard(y,drive);return fin(filt(y,'highpass',hp*.75,4),-1.5,.006)
def sub808(f,d,drive,fold,click,length=2.4,f1=3.2,seed=5,lp=None,hold=.05):
    t=T(length);x=sweep(t,f*f1,f,.022,250)*env(t,d,hold)
    y=clip(x,drive,.18) if drive else x
    if fold: y=.8*y+fold*filt(np.sin(np.pi*1.6*x*env(t,d*1.4)),'lowpass',1800)
    if lp: y=filt(y,'lowpass',lp)
    c=filt(white(len(t),seed),'bandpass',[1500,7000]);y=y+click*c/abs(c).max()*env(t,.003)
    return fin(y,fade=.05)
# ---------- synths, all on C, with the dirt printed in
def wow(t,seed,depth=9,rate=.7,flut=2.2):
    r=np.random.default_rng(seed);return 2**((depth*np.sin(2*np.pi*rate*t+r.uniform(0,6))+flut*np.sin(2*np.pi*6.3*t+r.uniform(0,6)))/1200)
def osc(kind,f,t,w,cents=0,ph=0):
    p=(np.cumsum(f*2**(cents/1200)*w)/R+ph)%1
    return {'saw':2*p-1,'sq':np.where(p<.5,1.,-1.),'pu':np.where(p<.22,1.,-1.)+.56,'tri':4*abs(p-.5)-1,'sin':np.sin(2*np.pi*p)}[kind]
def ladder(x,cut,res):
    """24 dB low pass that can move, in blocks of 32 samples on 1x rate"""
    x=down(x);n=len(x);cut=cut[::OS][:n];y=np.zeros(n);s=[0.]*4;fb=0.
    g=1-np.exp(-2*np.pi*np.minimum(cut,16000)/SR);x=x.tolist();g=g.tolist();k=res*3.6;out=[0.]*n
    from math import tanh
    a,b,c,d=0.,0.,0.,0.
    for i in range(n):
        u=tanh(x[i]*(1+k*.35)-k*d);q=g[i];a+=q*(u-a);b+=q*(a-b);c+=q*(b-c);d+=q*(c-d);out[i]=d
    return np.array(out)
def dust(x,seed,rate=26040,bits=12,lp=8500,hiss=.004,crack=5,sat=1.5,hp=45):
    """x at 1x. Old sampler: fewer bits, lower rate, then tape"""
    r=np.random.default_rng(seed);x=x/abs(x).max()
    x=np.tanh(x*sat+.12)-np.tanh(.12);x/=abs(x).max()
    idx=np.floor(np.arange(len(x))*rate/SR)*SR/rate;y=x[np.minimum(idx.astype(int),len(x)-1)]
    q=2**(bits-1);y=np.round(y*q)/q
    y=sg.sosfilt(sg.butter(3,lp/(SR/2),output='sos'),y);y=sg.sosfilt(sg.butter(2,hp/(SR/2),'high',output='sos'),y)
    e=sg.sosfiltfilt(sg.butter(1,6/(SR/2),output='sos'),abs(y));e=np.clip(e/e.max(),0,1)**.4
    h=sg.sosfilt(sg.butter(2,[900/(SR/2),9000/(SR/2)],'band',output='sos'),r.standard_normal(len(y)))
    y=y+hiss*h*e*3
    for _ in range(crack):
        p=int(r.uniform(.02,.75)*len(y));n=r.integers(20,60);y[p:p+n]+=(r.standard_normal(n)*np.exp(-np.arange(n)/8)*r.uniform(.03,.09)*e[p])[:len(y)-p]
    return y*.94/abs(y).max()
def syn(notes,L,oscs,cut0,cut1,cd,res,a,d,sus,rel,seed,held=None,depth=9,width=1,pan=True,**dk):
    """two takes with different drift make the sides"""
    t=T(L);held=held or L*.6;ch=[]
    for side in range(2):
        r=np.random.default_rng(seed*10+side);x=np.zeros(len(t))
        for f in notes:
            w=wow(t,seed+int(f),depth)
            for k,rt,ct,lv in oscs: x+=lv*osc(k,f*rt,t,w,ct+(r.uniform(-5,5)*width),r.uniform())
        x/=len(notes)**.7
        e=np.minimum(1,t/a)*(sus+(1-sus)*np.exp(-t/d))*np.where(t>held,np.exp(-(t-held)/rel),1)
        c=cut1+(cut0-cut1)*np.exp(-t/cd)
        ch.append(dust(ladder(x*.6,c,res)*e[::OS][:len(down(x))],seed+side*50,**dk))
    y=np.stack(ch,1);m=y.mean(1,keepdims=True);return trim(m+(y-m)*.38)
def trim(x):
    a=abs(x).max(1);k=np.nonzero(a>a.max()*.0015)[0][-1]+1;x=x[:k];n=int(.03*SR);w=np.ones(k);w[-n:]=np.cos(np.linspace(0,np.pi/2,n))**2;w[:40]*=np.linspace(0,1,40)
    x=x*w[:,None];return x*10**(-1/20)/abs(x).max()
C1=32.703;C2,C3,C4=C1*2,C1*4,C1*8
h=lambda b,*s:[b*2**(i/12) for i in s]
def S(kind): return kind
def build():
    o={}
    o['Kick 01 Punch']=kick(210,52,.028,.075,.045,.35,[1800,7000],2.2,mid=.25)
    o['Kick 02 Heavy']=kick(260,47,.034,.11,.06,.5,[2500,9000],3.6,seed=2,mid=.35)
    o['Kick 03 Tight']=kick(180,60,.018,.05,.03,.45,[1200,5000],2.6,seed=3,length=.35,mid=.3)
    o['Kick 04 Deep']=kick(150,42,.045,.17,.08,.3,[1500,6000],1.9,seed=4,length=.9)
    o['Kick 05 Crunch']=np.stack([dust(kick(230,55,.026,.085,.05,.4,[1500,6000],4.5,seed=6,mid=.5),6,bits=9,rate=22050,lp=9500,hiss=0,crack=0,hp=18,sat=2.2)]*1,1)[:,0]
    o['Snare 01 Crack']=snare(205,.045,2600,17000,.055,.14,1.2,2.0,11)
    o['Snare 02 Fat']=snare(178,.07,1300,14000,.085,.2,1.0,2.8,12,length=.6)
    o['Snare 03 Rim']=snare(340,.022,2200,13000,.022,.05,1.0,1.8,13,length=.25,ring=.35)
    s=snare(190,.07,1100,8000,.09,.15,.6,3.4,14,length=.5);o['Snare 04 Crunch']=dust(s,14,bits=9,rate=24000,lp=10500,hiss=0,crack=0,hp=18,sat=1.8)
    o['Clap 01 Tight']=clap(950,9000,.06,[0,.009,.019,.029],21,2.2)
    o['Clap 02 Long']=clap(700,12000,.11,[0,.012,.023,.037],22,2.8,.6)
    o['Closed Hat 01 Sharp']=hat(790,.018,11000,.45,1.1,31)
    o['Closed Hat 02 Tick']=hat(860,.009,12500,.6,1.3,32,.07,peak2=15000)
    o['Closed Hat 03 Metal']=hat(410,.026,6500,.12,.7,33,.16,2.4,peak2=9000)
    o['Closed Hat 04 Crisp']=hat(930,.013,10500,.25,1.2,34,.1,3.0)
    o['Closed Hat 05 Crunch']=dust(hat(480,.022,6000,.4,.9,35,.14,2.2),35,bits=8,rate=30000,lp=15000,hiss=0,crack=0,hp=18,sat=1.6)
    o['Open Hat 01 Sharp']=hat(790,.13,10500,.45,.8,36,.7)
    o['Open Hat 02 Metal']=hat(430,.2,6300,.15,.5,37,1.0,2.4,peak2=8800)
    o['808 01 Punch C']=sub808(C1,.75,2.8,.12,.3)
    o['808 02 Distorted C']=sub808(C1,.8,4.5,.25,.35,lp=5000)
    o['808 03 Short C']=sub808(C1,.28,2.6,.1,.4,1.2)
    o['808 04 Crunch C']=dust(sub808(C1,.65,6,.4,.4,lp=4000),44,bits=9,rate=20000,lp=6000,hiss=0,crack=0,hp=18,sat=1.6)
    det=[('saw',1,-11,.5),('saw',1,9,.5),('sq',.5,3,.35)]
    o['Dusty Stab Cm']=syn(h(C3,0,3,7,10),1.6,det,5200,600,.16,.35,.003,.35,.12,.25,51,.35)
    o['Dusty Stab Dim C']=syn(h(C3,0,3,6,11),1.6,[('pu',1,-8,.5),('saw',1,10,.5)],4600,560,.2,.45,.003,.4,.1,.3,52,.35,sat=2.2)
    o['Dusty Keys C']=syn([C3],2.8,[('tri',1,0,.7),('saw',1,7,.28),('sin',2,-6,.3)],3200,900,.5,.15,.004,1.1,.15,.5,53,1.8,depth=14)
    o['Dusty Lead C']=syn([C4*.5],2.2,[('sq',1,-9,.45),('saw',1,8,.5),('saw',2,-4,.15)],4200,2300,.3,.4,.008,.7,.7,.25,54,1.5,depth=16,sat=2.4)
    o['Dusty Reese C']=syn([C2],3.0,[('saw',1,-19,.5),('saw',1,17,.5),('sq',.5,0,.35)],1700,620,.8,.3,.006,1.5,.75,.3,55,2.3,sat=2.6,depth=5)
    o['Dusty Pad Cm']=syn(h(C3,0,3,7,14),4.5,[('saw',1,-14,.5),('saw',1,13,.5)],700,1500,1.8,.2,.5,3,.8,1.0,56,3.0,depth=18,hiss=.007,crack=12)
    o['Dusty Brass C']=syn(h(C2,0,12),1.8,[('saw',1,-7,.5),('saw',1,8,.5),('pu',1,2,.4)],700,2400,.09,.3,.02,.5,.55,.2,57,.9,sat=2.6)
    o['Dusty Pluck C']=syn([C3],1.6,[('pu',1,-5,.6),('tri',2,6,.35)],5200,300,.09,.5,.002,.3,.0,.2,58,1.2,sat=2.0)
    return o
def save24(p,x):
    x=np.clip(x,-1,1);i=(x*8388607).astype('<i4');b=i.reshape(-1,1).view(np.uint8).reshape(-1,4)[:,:3].tobytes();ch=1 if x.ndim==1 else 2
    with open(p,'wb') as f: f.write(b'RIFF'+struct.pack('<I',36+len(b))+b'WAVEfmt '+struct.pack('<IHHIIHH',16,1,ch,SR,SR*ch*3,ch*3,24)+b'data'+struct.pack('<I',len(b))+b)
ORD=lambda n:{'Kick':'Kicks','Snare':'Snares','Clap':'Claps','Closed':'Hi-Hats','Open':'Hi-Hats','808':'808','Dusty':'Synths'}[n.split()[0]]
def st(x): return x if x.ndim>1 else np.stack([x,x],1)
def pitched(x,semi): 
    r=2**(semi/12);n=int(len(x)/r);i=np.arange(n)*r;x=st(x);return np.stack([np.interp(i,np.arange(len(x)),x[:,c]) for c in(0,1)],1)
class Mix:
    def __init__(s,sec): s.b=np.zeros((int(sec*SR),2))
    def put(s,x,t,g,cut=None):
        x=st(x)
        if cut: 
            n=min(len(x),int(cut*SR));x=x[:n].copy();k=min(n,220);x[-k:]*=np.linspace(1,0,k)[:,None]
        a=int(t*SR);n=min(len(x),len(s.b)-a)
        if n>0:s.b[a:a+n]+=x[:n]*g
def beat(o,bpm,bars,rows,bass,syn_,swing=0):
    q=60/bpm/4;m=Mix(bars*16*q+1.2);r=np.random.default_rng(3)
    for name,g,pat in rows:
        L=len(pat)
        for i in range(bars*16):
            c=pat[i%L];t=i*q+(swing*q if i%2 else 0)
            if c in'xXo-': m.put(o[name],t,g*{'X':1,'x':.8,'o':.5,'-':.28}[c]*r.uniform(.93,1.0),1.5*q if 'Open' in name else None)
            elif c.isdigit():
                for j in range(int(c)): m.put(o[name],t+j*q/int(c),g*(.45+.4*j/int(c)))
    for name,g,ev in bass+syn_:
        for s0,ln,semi in ev:
            for rep in range(0,bars*16,64 if max(e[0] for e in ev)>=32 else 32): m.put(pitched(o[name],semi),(s0+rep)*q,g,ln*q)
    return m.b
if __name__=='__main__':
    out=sys.argv[1];o=build()
    for n,x in o.items():
        d=f'{out}/{ORD(n)}';os.makedirs(d,exist_ok=True);save24(f'{d}/{n}.wav',x)
        y=st(x).mean(1);F=np.fft.rfftfreq(max(len(y),SR),1/SR);sp=abs(np.fft.rfft(y,max(len(y),SR)))**2
        a=abs(y);pk=a.argmax()/SR*1000;t20=np.nonzero(sg.sosfiltfilt(sg.butter(1,60/(SR/2),output='sos'),a)>.1*sg.sosfiltfilt(sg.butter(1,60/(SR/2),output='sos'),a).max())[0][-1]/SR*1000
        w=y[:int(.1*SR)];print(f'{n:22}{len(y)/SR:5.2f}s peak@{pk:6.1f}ms -20dB {t20:6.0f}ms Schwerp {int((sp*F).sum()/sp.sum()):6} Hz  Haupt {F[sp.argmax()]:7.1f}  rms100 {20*np.log10(np.sqrt((w**2).mean())+1e-9):6.1f} corr {np.corrcoef(st(x)[:,0],st(x)[:,1])[0,1]:.2f}')
    # listening sample
    seq=[];marks=[];pos=0
    for n,x in o.items():
        gap=.28 if ORD(n) in('Kicks','Snares','Claps','Hi-Hats') else .25
        reps=2 if ORD(n) in('Hi-Hats','Kicks','Snares','Claps') else 1
        if not marks or marks[-1][1]!=ORD(n): marks.append((pos,ORD(n)))
        for _ in range(reps):
            y=st(x)[:int(2.2*SR)].copy();k=min(len(y)//4,4000);y[-k:]*=np.linspace(1,0,k)[:,None]
            seq+= [y*.8,np.zeros((max(int(gap*SR),int(.42*SR)-len(y)),2))];pos+=(len(y)+len(seq[-1]))/SR
        seq.append(np.zeros((int(.15*SR),2)));pos+=.15
    b1=beat(o,90,8,[('Kick 02 Heavy',.8,'X.....x.x.x.....X..x....x.x.....'),('Snare 02 Fat',.68,'....X.......X.......X.......X..o'),('Snare 01 Crack',.3,'....X.......X.......X.......X...'),('Closed Hat 01 Sharp',.34,'x-xox-xox-xox-xox-xox-xox-xox-x3'),('Open Hat 01 Sharp',.26,'..............x...............x.')],
        [('808 02 Distorted C',.5,[(0,5,5),(6,2,5),(8,2,5),(10,5,6),(16,3,5),(19,4,5),(24,2,1),(26,5,4)])],
        [('Dusty Stab Cm',.34,[(0,6,5),(11,4,5),(16,6,1),(27,4,6)]),('Dusty Lead C',.17,[(6,5,8),(12,4,5),(22,5,6),(28,4,4)])])
    b2=beat(o,144,8,[('Kick 01 Punch',.8,'X.....x...x.....x.....x.....x...'),('Snare 01 Crack',.7,'........X...............X.......'),('Clap 01 Tight',.45,'........X...............X.......'),('Closed Hat 02 Tick',.36,'x.x.x.x.x.x.x3x.x.x.x.x.x.4.x.6.'),('Closed Hat 04 Crisp',.16,'..x...x...x...x...x...x...x...x.'),('Open Hat 02 Metal',.24,'..............x.................')],
        [('808 01 Punch C',.62,[(0,6,5),(6,4,5),(10,6,8),(16,6,3),(22,6,3),(28,4,4)])],
        [('Dusty Reese C',.16,[(0,16,5),(16,16,3)]),('Dusty Pluck C',.36,[(0,3,5),(3,3,8),(6,6,4),(16,3,5),(19,3,3),(22,8,-1)]),('Dusty Stab Dim C',.2,[(12,4,5),(28,4,3)])])
    for nm,b in(('Takt 90 BPM',b1),('Takt 144 BPM',b2)):
        pk=abs(b).max();marks.append((pos,nm));b=b*.89/pk;seq+=[b,np.zeros((int(.4*SR),2))];pos+=(len(b)+len(seq[-1]))/SR
        print(nm,'peak vor Normalisierung %.2f rms %.1f'%(pk,20*np.log10(np.sqrt((b**2).mean()))))
    wf.write(f'{out}/../demo.wav',SR,(np.concatenate(seq)*32767).astype('int16'))
    for p,n in marks: print('%d:%04.1f %s'%(p//60,p%60,n))
    print('Ende',pos)
