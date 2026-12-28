"""Two strokes of the car's brass warning gong. Nothing plays during authoring."""
from pathlib import Path
import wave
import numpy as np

def make(destination):
    rate=22050
    t=np.arange(int(1.88*rate))/rate
    y=np.zeros_like(t)
    rng=np.random.default_rng(152)
    for start,force in ((.001,1.),(.359,.71)):
        s=np.maximum(0,t-start)
        ring=np.zeros_like(s)
        for freq,weight,decay in ((718,.442,3.84),(722,.333,3.6),(1221,.213,5.58),(1652,.128,6.93),
                                  (2551,.107,5.08),(3433,.062,8.33),(4741,.049,14.29)):
            ring+=np.sin(freq*s*2*np.pi)*weight*np.exp(-s*decay)
        ring+=rng.standard_normal(len(t))*.148*np.exp(-126*s)
        y+=force*ring*(1-np.exp(-s*710))
    y[-920:]*=np.linspace(1,0,920)
    with wave.open(str(destination),'wb')as audio:
        audio.setparams((1,2,rate,len(y),'NONE','PCM'))
        audio.writeframes(np.rint(y*29769/np.max(abs(y))).astype('<i2').tobytes())

if __name__=='__main__':
    make(Path(__file__).resolve().parents[2]/'Game/Audio/CarBell.wav')

