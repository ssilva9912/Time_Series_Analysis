"""Which advanced methods improve the range for the next daily close?

Compares the current model with HAR regressions on daily highs and lows (Corsi 2009), a Bayesian
stochastic volatility model, Bayesian model weights, and self-correcting (conformal) ranges.
Every forecast uses only earlier data, and options quotes are a day late, to be safe. Several
methods are tried on three markets, so a single small gain can be luck.

    pip install numpy pandas scipy arch yfinance
    python research/next_day_models.py
"""
import warnings
import numpy as np, pandas as pd, yfinance as yf
from scipy import stats
from scipy.special import gammaln, stdtr
from concurrent.futures import ProcessPoolExecutor
warnings.filterwarnings("ignore")
M={"Gold":("GC=F","^GVZ"),"Dollar":("DX-Y.NYB",None),"Oil":("CL=F","^OVX")}
TRAIN,STEP=1000,63
Q=np.array([.025,.975])

def tpdf(y,s,nu):   # Student-t scaled to standard deviation s
    c=np.sqrt(nu/(nu-2)); return stats.t.pdf(y/s*c,nu)*c/s
def tq(s,nu): return stats.t.ppf(Q,nu)[None]*(s*np.sqrt((nu-2)/nu))[:,None]
def iscore(y,q): return (q[:,1]-q[:,0])+40*np.maximum(q[:,0]-y,0)+40*np.maximum(y-q[:,1],0)

def har(lx,y2,extra=None):
    """Expanding regression of log variance on its day, week and month averages."""
    s=pd.Series(lx); X=[np.ones(len(lx)),s,s.rolling(5).mean(),s.rolling(22).mean()]
    if extra is not None: X.append(extra)
    X=np.column_stack(X); n=len(lx); out=np.full(n,np.nan)
    for e in range(TRAIN,n,STEP):
        a=slice(22,e-1); b=np.linalg.lstsq(X[a],lx[23:e],rcond=None)[0]
        scale=np.mean(y2[23:e])/np.mean(np.exp(X[a]@b))        # match the size of past returns
        k=np.arange(e,min(e+STEP,n)); out[k]=np.exp(X[k-1]@b)*scale
    return np.sqrt(out)

def bayes_sv(y):
    """Stochastic volatility with t errors. Volatility and all four parameters are inferred together,
    exactly, on a grid: a posterior over 320 parameter sets, updated every day."""
    s0=y[:250].std(); z=y/s0; G=41; g=np.linspace(-3.6,3.6,G)
    phis=np.array([.95,.97,.985,.995]); sig=np.array([.08,.13,.2,.3]); mus=np.array([-1.6,-1.0,-.5,0,.5]); nus=np.array([5.,8,12,30])
    P=np.empty((4,4,G,G)); X=np.empty((4,4,G))
    for i,p in enumerate(phis):
        for j,v in enumerate(sig):
            sd=v/np.sqrt(1-p*p); X[i,j]=g*sd; K=np.exp(-.5*((X[i,j][None]-p*X[i,j][:,None])/v)**2); P[i,j]=K/K.sum(1,keepdims=True)
    H=np.exp((X[:,:,None,None,:]+mus[None,None,:,None,None])/2)*np.ones((1,1,1,4,1))     # phi,sig,mu,nu,state
    nu=nus[None,None,None,:,None]; c=np.sqrt(nu/(nu-2)); lc=gammaln((nu+1)/2)-gammaln(nu/2)-.5*np.log(nu*np.pi)
    w=np.exp(-.5*g**2); f=np.ones(H.shape)*w/w.sum(); lp=np.zeros(H.shape[:-1])
    n=len(z); sd=np.full(n,np.nan); q=np.full((n,2),np.nan); pd_=np.full(n,np.nan)
    ladder=np.geomspace(.3,12,70)
    for t in range(n):
        f=np.einsum('ijmna,ijab->ijmnb',f,P,optimize=True) if t else f
        L=np.exp(lc-(nu+1)/2*np.log1p((z[t]*c/H)**2/nu))*c/H
        W=np.exp(lp-lp.max()); W/=W.sum()
        if t>=TRAIN:
            full=f*W[...,None]; pd_[t]=(full*L).sum()/s0; m=(full*H*H).sum(); sd[t]=np.sqrt(m)*s0
            # two-sided quantile of the mixture, by bisection on its cdf
            lo,hi=.5*np.sqrt(m),6*np.sqrt(m)
            hh=H.reshape(-1,4,G).transpose(1,0,2).reshape(4,-1); ff=full.reshape(-1,4,G).transpose(1,0,2).reshape(4,-1)
            keep=[(ff[k]>1e-6) for k in range(4)]
            A=[(hh[k][keep[k]],ff[k][keep[k]],nus[k]) for k in range(4)]; tot=sum(a[1].sum() for a in A)
            for _ in range(11):
                x=(lo+hi)/2; F=sum((a[1]*stdtr(a[2],x*np.sqrt(a[2]/(a[2]-2))/a[0])).sum() for a in A)/tot
                if F<.975: lo=x
                else: hi=x
            q[t]=np.array([-1,1])*(lo+hi)/2*s0
        fl=f*L; z_=fl.sum(-1); f=fl/z_[...,None]; lp=lp+np.log(z_)
    return sd,q,pd_

def nw(d,L=10):
    n=len(d); e=d-d.mean(); v=(e@e)/n
    for k in range(1,L+1): v+=2*(1-k/(L+1))*(e[k:]@e[:-k])/n
    return d.mean()/np.sqrt(v/n)

def run(name):
    from arch import arch_model
    sym,ix=M[name]; h=yf.Ticker(sym).history(start="2008-06-01",auto_adjust=False)[["High","Low","Close"]].dropna(); h=h[(h>0).all(axis=1)]
    h.index=h.index.tz_localize(None).normalize(); pc=h.Close.shift(1)
    r=100*np.log(h.Close/pc); tr=100*np.log(np.maximum(h.High,pc)/np.minimum(h.Low,pc)); ok=(r.abs()<35)&r.notna(); iv=None
    if ix:
        v=yf.Ticker(ix).history(start="2008-06-01",auto_adjust=False)["Close"]; v.index=v.index.tz_localize(None).normalize()
        iv=(v.reindex(h.index).ffill(limit=5)/np.sqrt(252)).shift(1); ok&=iv.notna()        # a day late, to be safe
    r,tr=r[ok],tr[ok]; y=r.values; n=len(y); dates=r.index; iv=iv[ok].values if ix else None
    y2=y*y; rng=np.maximum(tr.values,.1*np.median(tr.values))**2/(4*np.log(2)); lx=np.log(rng)
    mu=np.zeros(n); sg=np.full(n,np.nan); nu=np.full(n,np.nan)
    for e in range(TRAIN,n,STEP):
        res=arch_model(pd.Series(y),mean="AR",lags=1,dist="t").fit(last_obs=e,disp="off"); k=slice(e,min(e+STEP,n)); f=res.forecast(horizon=1,start=e-1)
        m=k.stop-e; sg[k]=np.sqrt(f.variance.values[:m,0]); mu[k]=f.mean.values[:m,0]; nu[k]=max(res.params["nu"],2.5)
    sv,qsv,psv=bayes_sv(y)
    T=np.arange(TRAIN,n); yy=y[T]-mu[T]; nn=nu[T]; ns=np.unique(nn)
    S={"GARCH-t":sg}
    cur="GARCH-t"
    lag=lambda v:np.r_[v[0],v[:-1]]                        # forecast for t uses the row dated t-1
    if ix:
        ivl=lag(iv); sc=np.full(n,np.nan)
        for e in range(TRAIN,n,STEP): sc[e:e+STEP]=y2[:e].mean()/np.mean(ivl[:e]**2)
        ivv=ivl**2*sc; cur="current (GARCH-t + options)"; S[cur]=np.sqrt((sg**2+ivv)/2)
    S["high-low HAR"]=har(lx,y2)
    if ix: S["HAR + options"]=har(lx,y2,np.log(iv**2))
    S["average: current + HAR"]=np.sqrt((S[cur]**2+S["high-low HAR"]**2)/2)
    S["average: current + HAR + Bayes SV"]=np.sqrt((S[cur]**2+S["high-low HAR"]**2+sv**2)/3)
    def quant(s):
        o=np.empty((len(T),2))
        for v in ns: i=nn==v; o[i]=tq(s[T][i],v)
        return o
    D={k:(quant(s),tpdf(yy,s[T],nn)) for k,s in S.items()}
    D["Bayes SV (exact posterior)"]=(qsv[T],psv[T])
    # Bayesian model weights with forgetting: past log scores decide each day's mix (scale average)
    base=[k for k in ("GARCH-t",cur,"high-low HAR","HAR + options") if k in S]; base=list(dict.fromkeys(base)); lw=np.zeros(len(base)); mix=np.empty(len(T))
    for i,t in enumerate(T):
        w=np.exp(lw-lw.max()); w/=w.sum(); mix[i]=np.sqrt(sum(a*S[k][t]**2 for a,k in zip(w,base)))
        lw=.98*lw+np.log([D[k][1][i] for k in base])
    full=np.full(n,np.nan); full[T]=mix; D["Bayesian model weights"]=(quant(full),tpdf(yy,mix,nn))
    # Adaptive conformal: nudge the tail level after each hit or miss
    a=.05; qa=np.empty((len(T),2)); s=S[cur][T]
    for i in range(len(T)):
        z=stats.t.ppf(1-np.clip(a,.002,.3)/2,nn[i])*np.sqrt((nn[i]-2)/nn[i])*s[i]; qa[i]=-z,z; a+=.01*(.05-(abs(yy[i])>z))
    D["current + self-correcting (ACI)"]=(qa,None)
    b=iscore(yy,D[cur][0]); lb=np.log(D[cur][1]); half=len(T)//2
    out=[f"\n{name}: {len(T)} days, {dates[T[0]].date()} to {dates[-1].date()}; baseline = {cur}",f"  {'':36s}  in 95%  worst yr  range score vs base (t; halves)      log score gain x1000 (t)"]
    yr=pd.Series(dates[T].year)
    for k,(q,p) in D.items():
        hit=(yy>=q[:,0])&(yy<=q[:,1]); d=b-iscore(yy,q); wy=pd.Series(hit).groupby(yr.values).mean(); cnt=yr.value_counts()
        wy=wy[[c for c in wy.index if cnt[c]>100]].min(); base_=k==cur
        l=np.log(p)-lb if p is not None else None
        out.append(f"  {k:36s}  {100*hit.mean():5.1f}%   {100*wy:5.1f}%   "+("baseline" if base_ else f"{100*d.mean()/b.mean():+5.1f}% (t {nw(d):+.1f}; {100*d[:half].mean()/b[:half].mean():+.1f}%, {100*d[half:].mean()/b[half:].mean():+.1f}%)".ljust(38)+(f"{1000*l.mean():+6.1f} (t {nw(l):+.1f})" if l is not None else "")))
    return "\n".join(out)
if __name__=="__main__":
    with ProcessPoolExecutor(3) as p: print(*p.map(run,M))
