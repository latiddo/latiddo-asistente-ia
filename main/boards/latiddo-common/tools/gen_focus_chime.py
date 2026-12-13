# Generates main/assets/common/latiddo_focus.ogg (Focus mode: end of a block / of a break).
# Needs PyAV + numpy: python gen_focus_chime.py ../../../assets/common/latiddo_focus.ogg
# Softer and shorter than latiddo_alarm.ogg: two gentle rising notes ("ding-dong" upwards),
# plain sines with a soft second harmonic, no saturation, slow decay; peak about -4 dBFS.
# Mono 16 kHz, Opus 60 ms (as latiddo_alarm.ogg).
import sys, numpy as np, av
OUT = sys.argv[1]
SR = 16000

def note(f, dur, decay):
    t = np.arange(int(SR * dur)) / SR
    w = np.sin(2 * np.pi * f * t) + 0.18 * np.sin(2 * np.pi * 2 * f * t)
    a = int(SR * 0.012)                                   # soft attack
    env = np.exp(-t * decay)
    env[:a] *= np.linspace(0, 1, a)
    r = int(SR * 0.02)                                    # no click at the end
    env[-r:] *= np.linspace(1, 0, r)
    return w * env

silence = lambda d: np.zeros(int(SR * d))
# B5 then E6 (a fourth up), the second one a little longer
sig = np.concatenate([silence(0.02), note(988, 0.26, 7.0), silence(0.04), note(1319, 0.42, 5.5), silence(0.04)])
sig = (sig / np.max(np.abs(sig)) * 0.55 * 32767).astype(np.int16)   # about -4 dBFS once decoded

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
