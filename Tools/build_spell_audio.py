"""Render the Splatfall spell bank. Python 3 + NumPy. No external samples."""
import re
import wave
from pathlib import Path
import numpy as np

ROOT = Path(__file__).resolve().parents[1]
BANK = ROOT / "RawAssets/Audio"
SR = 32000
TAU = 2 * np.pi
# Each group has a common timbre. Within it, each move has its own pulse score
# in milliseconds, from the first contact through the last aftershock.
GROUPS = {
    "fire": (113, "fireball:0,72 cinder:0,32,54 flare:0,155 firewall:0,48,96,144 detonate:0,105,132 thermal:0,62,180 sunfall:0,170,265"),
    "ice": (823, "frost:0,46,92 rime:0,27 whiteout:0,55,95,125,147 prison:0,120 icewall:0,42,84,126 flashfreeze:0,24,106 winterhold:0,130,245"),
    "volt": (354, "chain:0,75,135 fulgur:0,19 staticarc:0,35,64,88 beacon:0,165 conduction:0,46,138 tempest:0,92,153,183 thundercrown:0,55,110,220 stormdebt:0,18,190"),
    "void": (92, "voidbolt:0,118 hex:0,65,196 downpour_hexer:0,38,85,145 flashfreeze_hexer:0,28,115"),
    "light": (528, "sunlance:0,45 sanctuary:0,145 radiance:0,80,160 celestial:0,100,175,225 revelation:0,202 judgment:0,55,165 trinity_cleric:0,90,180"),
    "life": (396, "renewal:0,95,190 mend:0,56 purify:0,32,120 hallow:0,143 veil:0,60,102 rebirth:0,180,260 seraph:0,50,100,150 daybreak:0,85,210 haven:0,115 sunthread:0,37,74,111"),
    "bow": (237, "pinshot:0,30 windpiercer:0,98 arrowrain:0,32,59,87,120,161 hawkeye:0,17,125"),
    "stone": (76, "shockwave:0,75 leap:0,38,118 split:0,125 earthbreaker:0,81,154,220 anchorfall:0,40 rockfall:0,44,103,174 landswrath:0,128,254"),
    "wind": (174, "downpour:0,32,75,130,196 gale:0,85,135"),
    "ward": (312, "guard:0,34 intercept:0,72 iron:0,53,95 sentinel:0,140 eternal:0,78,156 bastion:0,59,155 prismatic:0,23,46,69 protect:0,110 shell:0,39,112"),
    "steel": (193, "runeblade:0,69 bash:0,24 cleave:0,108 rush:0,39,78 breakarmor:0,18,128 lionheart:0,72,133 heavenfall:0,160 wrath:0,42,89,143 trinity:0,90,180"),
}


def render(group, hz, beats, rank, seed, spell=None):
    rng = np.random.default_rng(seed)
    cast = rank == 0
    soft = group in ("life", "light", "ward")
    length = .52 if cast else .55 + .13 * rank + beats[-1] / 1000
    t = np.arange(round(SR * length)) / SR
    out = np.zeros_like(t)

    def tone(at, f, end, decay, gain, attack=.001, bite=0):
        x = np.maximum(0, t - at)
        # Exponential pitch envelope with an independently decaying FM edge.
        sweep = decay * .29
        phase = TAU * (end*x + (f-end)*sweep*(-np.expm1(-x/sweep)))
        phase += bite*np.sin(phase*1.47)*np.exp(-x/.034)
        out[:] += gain*np.sin(phase)*np.minimum(x/attack, 1)*np.exp(-x/decay)

    def air(at, low, high, decay, gain, attack=.001, reverse=False):
        x = np.maximum(0, (at-t) if reverse else (t-at))
        size = 1 << (len(t)-1).bit_length()
        freq = np.fft.rfftfreq(size, 1/SR)
        band = (freq/high)**2
        shape = np.exp(-band) * (1-np.exp(-(freq/low)**2))
        noise = np.fft.irfft(np.fft.rfft(rng.standard_normal(size))*shape, size)[:len(t)]
        out[:] += gain*noise/noise.std()*np.minimum(x/attack, 1)*np.exp(-x/decay)

    if cast:
        air(.484, 240, 3600, .119, .18, .015, True)
        tone(0, 430, 81, .036, .33)
        rising = group != "void"
        a, b = (hz*.48, hz*2.3) if rising else (hz*4, hz*.44)
        tone(.014, a, b, .49, .49, .39, 1 if not soft else 0)
        if group in ("fire", "stone", "void"):
            air(.48, 65, 450, .15, .35, .021, True)
        for i, ms in enumerate(beats):
            at = .16 + ms/1000
            if group in ("volt", "fire", "bow", "wind"):
                air(at, 700, 7200, .009, .13)
            else:
                tone(at, hz*(2+i*.5), hz*(2+i*.5), .078, .12)
        out *= np.clip((.49-t)/.045, 0, 1)
    else:
        # Dry leading edge, then a delayed pressure wave with speaker harmonics.
        weight = .37 if soft else 1
        if rank == 3 and spell == "chain":
            weight = .47
        air(0, 950, 8500, .009, .24*weight)
        bass = (87, 67, 49)[rank-1] * rng.uniform(.94, 1.06)
        tone(.012, 233, bass, .066+.026*rank, .75*weight, .002, .75)
        tone(.014, 391, bass*2, .053, .32*weight)
        if rank >= 2:
            air(.038, 72, 580, .087, .20*weight)
            # Mid-bass makes the strike legible on smaller speakers.
            tone(.018, 312, 119, .088, .32*weight, .003, .85)
        if rank == 3:
            tone(.108, 168, 48, .158, .77*weight, .003, 1.05)
            tone(.11, 321, 142, .089, .36*weight, .002, .8)
            air(.109, 110, 1400, .094, .23*weight)
        for i, ms in enumerate(beats):
            at = ms/1000
            g = 1 if not i else .65/(1+i*.18)
            f = hz * (1 + i*.12)
            if group == "fire":
                air(at, 85, 830, .128, .45*g)
                air(at, 510, 4300, .05, .16*g)
                tone(at, f*3, f*.65, .116, .42*g, bite=3)
            elif group == "ice":
                air(at, 1500, 9400, .035, .16*g)
                for ratio in (1, 1.61, 2.78, 4.19):
                    tone(at, f*ratio*1.14, f*ratio, .21/ratio, .31*g/ratio**.45)
            elif group == "volt":
                air(at, 1100, 9800, .017, .32*g)
                tone(at, f*4, f*.34, .034, .68*g, bite=4)
            elif group == "void":
                tone(at, f*4, 46, .21, .56*g, bite=2)
                tone(at, f*4.08, 51, .19, .42*g)
                air(at+.22, 155, 1450, .082, .21*g, .012, True)
            elif soft:
                for ratio in (1, 2.01, 3.04 if group != "ward" else 2.63):
                    note = hz*(1, 1.5, 2, 2.5)[i]*ratio
                    tone(at, note, note, .29/ratio, .43*g/ratio, .018 if group=="life" else .002)
                air(at, 440, 5200, .105, .075*g)
                if group == "ward":
                    tone(at, 810, 185, .048, .48*g, bite=2)
            elif group == "stone":
                air(at, 68, 615, .125, .46*g)
                air(at, 400, 3200, .038, .21*g)
                tone(at, 205, f, .095, .5*g, bite=2)
            elif group == "bow":
                tone(at, 2350, f, .023, .41*g)
                tone(at, f*1.26, f, .079, .48*g, bite=1.6)
                air(at, 610, 6200, .024, .25*g)
            elif group == "wind":
                air(at, 320, 4200, .095, .24*g, .021)
                tone(at, f*3, f, .05, .22*g)
            else:
                air(at, 680, 7100, .039, .2*g)
                for ratio in (1, 2.75, 4.31, 7.16):
                    tone(at, f*ratio*1.18, f*ratio, .106, .29*g, bite=1)
        if rank == 3 and spell == "fireball":
            air(.021, 90, 1250, .148, .54, .005)
            tone(.026, 164, 54, .16, .56, .004, 1.2)
        if rank == 3 and spell == "chain":
            for delay, gain in ((0, .84), (.012, .39), (.075, .41), (.135, .34)):
                air(delay, 1650, 8800, .007, gain, .0004)
                tone(delay, 2350, 720, .012, gain*.47, .0004, 2.7)
        if group in ("fire", "stone", "ice", "volt"):
            for at in rng.uniform(.06, length*.74, 9+3*rank):
                air(at, 970, 6400, rng.uniform(.002, .01), .082*(1-at/length))
    if rank == 3:
        # Carve a short breath before the aftershock; retain the pitched tail.
        dip = np.clip((t-.058)/.017, 0, 1) * np.clip((.110-t)/.009, 0, 1)
        out *= 1 - (.43 if soft else .83)*dip
    # Short diffuse reflections and soft saturation. Preserve level differences.
    dry = np.tanh(out*1.46) * np.clip(t/.001, 0, 1)
    wet = dry.copy()
    for delay, gain in ((.031,.135), (.053,-.109), (.083,.094), (.129,.066), (.177,-.045)):
        n = round(delay*SR)
        wet[n:] += dry[:-n]*gain
    wet *= np.clip((t[-1]-t)/.065, 0, 1)
    peak = (.63, .67, .79, .88)[rank]
    return np.round(wet * (32767*peak/np.max(np.abs(wet)))).astype("<i2")


def save(path, samples):
    with wave.open(str(path), "wb") as stream:
        stream.setparams((1, 2, SR, 0, "NONE", "NONE"))
        stream.writeframes(samples.tobytes())


def main():
    styles = re.findall(r'\{"(\w+)",', (ROOT/"Source/Splatfall/SFSpellStyle.h").read_text())
    bank = {}
    for group, (base, scores) in GROUPS.items():
        for index, entry in enumerate(scores.split()):
            name, rhythm = entry.split(":")
            beats = list(map(int, rhythm.split(",")))
            hz = base * 2**(((index*5)%11-5)/24)
            seed = int.from_bytes(name.encode(), "little")
            for rank, suffix in enumerate(("cast", "hit_1", "hit_2", "hit_3")):
                bank[name, suffix] = render(group, hz, beats, rank, seed+rank, name)
    assert set(styles) == {k[0] for k in bank}
    assert len({s.tobytes() for s in bank.values()}) == len(styles)*4
    for (name, suffix), samples in bank.items():
        assert samples[0] == samples[-1] == 0 and 12000 < abs(samples).max() < 29000
        save(BANK/f"spell_{name}_{suffix}.wav", samples)
    print(len(bank), "distinct cues")
    demo = []
    for name, rank in zip("cinder fireball sunfall frost chain voidbolt renewal arrowrain earthbreaker".split(), "123223223"):
        demo.extend((bank[name,"cast"]//2, np.zeros(2200,"<i2"), bank[name,"hit_"+rank], np.zeros(6200,"<i2")))
    save(ROOT.parent/"Spell-SFX-Preview.wav", np.concatenate(demo))


if __name__ == "__main__":
    main()
