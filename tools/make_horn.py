import numpy as np, wave
R=44100; T=2.6; t=np.arange(int(R*T))/R; rng=np.random.default_rng(1)
v=np.zeros_like(t)
# 5-chime locomotive horn chord; each chime starts slightly flat and late, like real air valves
for k,(f,g) in enumerate([(311,1.0),(370,.9),(415,.75),(494,.7),(622,.45)]):
    d=k*.012; u=np.clip(t-d,0,None)
    fr=f*(1-.045*np.exp(-u/.07))*(1+.0022*np.sin(2*np.pi*(4.3+k*.4)*u))
    ph=2*np.pi*np.cumsum(fr)/R
    tone=sum(np.sin(h*ph+h*k)*(1/h**.9)*np.exp(-((h*f-1100)/2300.)**2) for h in range(1,14))
    v+=g*tone*np.clip(u/(.09+k*.008),0,1)
air=np.convolve(rng.standard_normal(len(t)),np.ones(9)/9,'same')
v=np.tanh(v*.55)+air*.07*np.clip(t/.03,0,1)
v*=np.clip((2.05-t)/.28,0,1)                       # horn released
for d,g in ((.19,.22),(.37,.13),(.53,.07)):        # outdoor echo
    n=int(d*R); v[n:]+=g*v[:-n].copy()
v*=np.clip((T-t)/.1,0,1); v=v/np.abs(v).max()*.92
with wave.open('FeffeTrain_horn.wav','wb') as w:
    w.setnchannels(1); w.setsampwidth(2); w.setframerate(R); w.writeframes((v*32767).astype('<i2').tobytes())
