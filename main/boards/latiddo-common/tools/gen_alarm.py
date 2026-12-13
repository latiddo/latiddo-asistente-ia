# Generates main/assets/common/latiddo_alarm.ogg (the timer/reminder alarm, original sound).
# Needs PyAV + numpy: python gen_alarm.py ../../../assets/common/latiddo_alarm.ogg
# Two groups of three double beeps. Full wave (soft tanh over note + fifth), a short plateau
# before the decay, peak about -0.6 dBFS once decoded, no clipping.
# Mono 16 kHz, Opus 60 ms.
import sys, numpy as np, av
OUT = sys.argv[1]
SR = 16000

def tone(f1, f2, dur):
    t = np.arange(int(SR * dur)) / SR
    w = np.sin(2 * np.pi * f1 * t) + 0.35 * np.sin(2 * np.pi * f2 * t)
    w = np.tanh(2.0 * w) / np.tanh(2.0 * 1.35)          # saturación suave: más nivel RMS
    a, hold = int(SR * 0.005), 0.05
    env = np.where(t < hold, 1.0, np.exp(-(t - hold) * 6.0))
    env[:a] *= np.linspace(0, 1, a)
    r = int(SR * 0.008)                                  # final sin clic
    env[-r:] *= np.linspace(1, 0, r)
    return w * env

silence = lambda d: np.zeros(int(SR * d))
# "titi": a double beep (note, then a fourth up); a group is three of them; two groups with a
# short pause in between ("titi titi titi ... titi titi titi")
titi = lambda: np.concatenate([tone(1319, 1976, 0.09), silence(0.03), tone(1760, 2637, 0.14)])
group = lambda: np.concatenate([titi(), silence(0.11), titi(), silence(0.11), titi()])
sig = np.concatenate([silence(0.02), group(), silence(0.45), group(), silence(0.06)])
sig = (sig / np.max(np.abs(sig)) * 0.66 * 32767).astype(np.int16)   # ~-0.6 dBFS once decoded (Opus overshoots)

with av.open(OUT, "w", format="ogg") as c:
    s = c.add_stream("libopus", rate=SR, layout="mono")
    s.bit_rate = 32000
    s.codec_context.options = {"frame_duration": "60", "application": "audio"}
    frame = av.AudioFrame.from_ndarray(sig.reshape(1, -1), format="s16", layout="mono")
    frame.sample_rate = SR
    for p in s.encode(frame):
        c.mux(p)
    for p in s.encode(None):
        c.mux(p)
print(OUT, len(sig) / SR, "s")
