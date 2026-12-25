"""Records every line the Oracle can say and packs them into oracle.vox for the SD card.

    pip install piper-tts scipy            (plus sherpa-onnx for --check)
    python tools/voice/make_pack.py --model en_GB-vctk-medium.onnx --out oracle.vox

The model is Piper's en_GB-vctk-medium (109 speakers, trained on the CC BY 4.0 VCTK corpus).
Speaker p245 is a man from Dublin. Other Irish men in it: p298 Tipperary, p364 Donegal,
p292 and p304 Belfast. Its .onnx.json file must sit next to it.

--check DIR transcribes each clip with a speech recognizer (sherpa-onnx's
sherpa-onnx-nemo-parakeet-tdt-0.6b-v2-int8) and records it again when the words don't match.
"""
import argparse, difflib, json, os, re, struct, sys, unicodedata
from concurrent.futures import ProcessPoolExecutor, as_completed

for v in ("OMP_NUM_THREADS", "OPENBLAS_NUM_THREADS"):
    os.environ.setdefault(v, "1")            # one process per core instead
import numpy as np
from scipy.signal import butter, sosfilt, sosfiltfilt

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from list_lines import list_lines

ROMAN = dict(I=1, V=5, X=10)
MONTHS = "January February March April May June July August September October November December".split()
HOUSES = "first second third fourth fifth sixth seventh eighth ninth tenth eleventh twelfth".split()
COLOURS = "crimson emerald gold silver amber navy rose violet turquoise indigo copper sea green".split()


GREETING = re.compile(r"(Ah|I see you|Ask|Thank you|Listen|Hello), \w+\.$|Forget \w+ forever")


def roman(s):
    v = [ROMAN[c] for c in s]
    return sum(-a if a < b else a for a, b in zip(v, v[1:] + [0]))


def ordinal(n):
    return f"{n}{'th' if 10 <= n % 100 <= 20 else {1: 'st', 2: 'nd', 3: 'rd'}.get(n % 10, 'th')}"


def spoken(t):
    """What he says for a sentence as it stands on the screen."""
    if m := re.fullmatch(r"(Love|Work|Energy) +(\*+)\.*", t):
        n = len(m[2])
        return f"{m[1]}, {['one', 'two', 'three', 'four', 'five'][n - 1]} star{'s' * (n > 1)}."
    if m := re.fullmatch(r"Lucky (\d+),", t):
        return f"Your lucky number is {m[1]},"
    if t.strip(". ") in COLOURS + ["sea green"]:
        return f"and your lucky colour is {t.strip('. ')}."
    if (m := re.fullmatch(r"(\w+) (\d+)\.", t)) and m[1] in MONTHS:
        return f"the {ordinal(int(m[2]))} of {m[1]}."
    if m := re.fullmatch(r"(Fire|Earth|Air|Water) (\d+)([,.])", t):
        return f"{m[1]}, {ONES[int(m[2])]}{m[3]}"
    if m := re.fullmatch(r"(\d+)\w\w house( \(R\))?\.", t):
        return f"in the {HOUSES[int(m[1]) - 1]} house{', retrograde' if m[2] else ''}."
    t = re.sub(r" \d+ deg\b", "", t)
    t = re.sub(r"card ([IVX]+)\.", lambda m: f"card {roman(m[1])}.", t)
    t = t.replace("card 0.", "card zero.")
    t = re.sub(r"^\(R\) marks", "The letter R marks", t).replace(" (R)", ", retrograde")
    t = re.sub(r"-(\d)", r"minus \1", t)
    t = re.sub(r"\b[A-Z]{3,}\b", lambda m: m[0].lower(), t)     # button names
    t = t.replace("myaccount.google.com/apppasswords", "my account, dot google dot com, slash app passwords")
    if t.endswith(":"):
        t = t[:-1] + "."
    t = t.replace("...", ".").strip()
    return t if t[-1] in ".,!?" else t + ("," if t[0].islower() else ".")


def pause_ms(t):
    return 90 if t.endswith(",") else 300


# ------------------------------------------------------------------ recording -
STEPS = [7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97,
         107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796,
         876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428,
         4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350,
         22385, 24623, 27086, 29794, 32767]
MOVES = [-1, -1, -1, -1, 2, 4, 6, 8]


def adpcm(pcm):
    """IMA ADPCM, low nibble first; src/adpcm.h decodes it."""
    pred = idx = 0
    out = bytearray()
    for i, s in enumerate(pcm.tolist() + [0] * (len(pcm) % 2)):
        step, diff, code = STEPS[idx], s - pred, 0
        if diff < 0:
            code, diff = 8, -diff
        d = step >> 3
        if diff >= step: code |= 4; diff -= step; d += step
        if diff >= step >> 1: code |= 2; diff -= step >> 1; d += step >> 1
        if diff >= step >> 2: code |= 1; d += step >> 2
        pred = max(-32768, min(32767, pred - d if code & 8 else pred + d))
        idx = max(0, min(88, idx + MOVES[code & 7]))
        if i & 1: out[-1] |= code << 4
        else: out.append(code)
    return bytes(out)


def polish(a, rate):
    """Trims silence and makes the clip loud and even, to sit well above the amplifier's hiss."""
    a = sosfiltfilt(butter(2, 110, "high", fs=rate, output="sos"), a)
    env = np.sqrt(sosfiltfilt(butter(1, 12, fs=rate, output="sos"), a * a).clip(1e-12))
    loud = np.flatnonzero(env > env.max() * 0.02)
    lo, hi = max(0, loud[0] - rate // 50), min(len(a), loud[-1] + rate // 20)
    a, env = a[lo:hi], env[lo:hi]
    ref = np.sqrt(np.mean(a[env > env.max() * 0.15] ** 2))
    a = a * (np.maximum(env, ref * 0.15) / ref) ** -0.4       # 1.7:1 compression
    a = a + 0.5 * sosfilt(butter(1, [1500, 5000], "band", fs=rate, output="sos"), a)   # clearer on a tiny speaker
    a *= 0.17 / np.sqrt(np.mean(a[env > env.max() * 0.15] ** 2))
    a = np.where(abs(a) > 0.6, np.sign(a) * (0.6 + 0.32 * np.tanh((abs(a) - 0.6) / 0.32)), a)
    fade = min(len(a) // 4, rate // 100)
    a[:fade] *= np.linspace(0, 1, fade)
    a[-fade:] *= np.linspace(1, 0, fade)
    return (a * 32767).astype(np.int16)


class Recorder:
    def __init__(self, o):
        import onnxruntime as ort
        from piper_tts.phonemize_espeak import EspeakPhonemizer
        self.o, self.cfg = o, json.load(open(o.model + ".json"))
        so = ort.SessionOptions()
        so.intra_op_num_threads = so.inter_op_num_threads = 1
        self.tts = ort.InferenceSession(o.model, so)
        self.espeak = EspeakPhonemizer()
        self.rate = self.cfg["audio"]["sample_rate"]
        self.asr = None
        if o.check:
            import sherpa_onnx
            self.asr = sherpa_onnx.OfflineRecognizer.from_transducer(
                *(f"{o.check}/{n}.int8.onnx" for n in ("encoder", "decoder", "joiner")), f"{o.check}/tokens.txt",
                model_type="nemo_transducer", num_threads=1)

    def say(self, text):
        ids, out = self.cfg["phoneme_id_map"], []
        for sentence in self.espeak.phonemize(self.cfg["espeak"]["voice"], text):
            seq = ids["^"] + ids["_"]
            # A lone "ah" comes out as "arr", since most words with this vowel have an r in them.
            # "Neptchoon" gets swallowed, so it is said as "Neptoon".
            phonemes = re.sub("^ˈɑː,", "ˈaː,", "".join(sentence)).replace("ɛptjuːn", "ɛptuːn")
            for c in unicodedata.normalize("NFD", phonemes):
                if c in ids: seq += ids[c] + ids["_"]
            seq += ids["$"]
            out.append(self.tts.run(None, dict(
                input=np.array([seq], np.int64), input_lengths=np.array([len(seq)], np.int64),
                scales=np.array([0.6, self.o.slow, 0.75], np.float32),
                sid=np.array([self.cfg["speaker_id_map"][self.o.speaker]], np.int64)))[0].squeeze())
            out.append(np.zeros(self.rate // 5, np.float32))
        return np.concatenate(out[:-1]).astype(np.float64)

    def heard(self, a):
        s = self.asr.create_stream()
        pad = np.zeros(self.rate // 3)
        s.accept_waveform(self.rate, np.concatenate([pad, a / 32768, pad]).astype(np.float32))
        self.asr.decode_stream(s)
        return s.result.text

    def record(self, text):
        best = (-1.0, None, "")
        # Each name is checked in one of its eight greetings; the rest differ by a word or two.
        check = self.asr and not GREETING.match(text)
        for _ in range(self.o.tries if check else 1):
            a = polish(self.say(text), self.rate)
            if not check: return 1.0, a, ""
            h = self.heard(a)
            score = difflib.SequenceMatcher(None, letters(text), letters(h), autojunk=False).ratio()
            if score > best[0]: best = (score, a, h)
            if score >= 0.94: break
        return best


def letters(t):
    from_digits = lambda m: SMALL[int(m[0])] if int(m[0]) < len(SMALL) else m[0]
    return re.sub(r"[^a-z]", "", re.sub(r"\d+", from_digits, re.sub(r"(\d)(st|nd|rd|th)\b", r"\1", t)).lower()
                  .replace("colour", "color"))


ONES = ("zero one two three four five six seven eight nine ten eleven twelve thirteen fourteen fifteen sixteen "
        "seventeen eighteen nineteen").split()
SMALL = ONES + [t + (ONES[i] if i else "") for t in "twenty thirty forty fifty sixty seventy eighty ninety".split()
                for i in range(10)] + ["onehundred"]


def work(o, items):
    global REC
    if "REC" not in globals(): REC = Recorder(o)
    out = []
    for key, text in items:
        score, a, heard = REC.record(text)
        out.append((key, text, score, heard, len(a), adpcm(a)))
    return out


def fnv(key):
    h = 2166136261
    for b in key.encode(): h = (h ^ b) * 16777619 & 0xFFFFFFFF
    return h


def read_pack(path):
    data = open(path, "rb").read()
    count = struct.unpack_from("<I", data, 8)[0]
    out = {}
    for h, at, sp in struct.iter_unpack("<III", data[64:64 + 12 * count]):
        samples = sp & 0xFFFFFF
        out[h] = (samples, (sp >> 24) * 10, data[at:at + (samples + 1) // 2])
    return out


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--model", required=True)
    p.add_argument("--speaker", default="p245")
    p.add_argument("--label", default="Irish man, Dublin")
    p.add_argument("--slow", type=float, default=1.12, help="1 is the model's own pace, more is slower")
    p.add_argument("--check", help="folder of the speech recognizer")
    p.add_argument("--tries", type=int, default=4)
    p.add_argument("--jobs", type=int, default=os.cpu_count())
    p.add_argument("--only", help="record only sentences matching this pattern (for a quick listen)")
    p.add_argument("--keep", help="an earlier oracle.vox: take what it has and record only what is new or matches --only")
    p.add_argument("--report", help="write each line's score and what the recognizer heard")
    p.add_argument("--out", default="oracle.vox")
    o = p.parse_args()

    everything = list_lines()
    kept = read_pack(o.keep) if o.keep else {}
    lines = [(k, spoken(t)) for k, t in everything.items()
             if (o.only and re.search(o.only, t)) or (kept and fnv(k) not in kept) or not (o.only or kept)]
    chunks = [lines[i::max(1, len(lines) // 24)] for i in range(max(1, len(lines) // 24))]
    clips, report = {}, []
    rate = json.load(open(o.model + ".json"))["audio"]["sample_rate"]
    with ProcessPoolExecutor(o.jobs) as pool:
        for n, f in enumerate(as_completed([pool.submit(work, o, c) for c in chunks]), 1):
            done = f.result()
            for key, text, score, heard, samples, data in done:
                h = fnv(key)
                if h in clips: raise SystemExit(f"hash clash: {key}")
                clips[h] = (samples, pause_ms(text), data)
                report.append((score, text, heard))
            if n % 20 == 0: print(f"{n * 100 // len(chunks)}%", flush=True)

    for key in everything:
        if fnv(key) in kept: clips.setdefault(fnv(key), kept[fnv(key)])
    at = 64 + 12 * len(clips) + 4
    index, body = b"", []
    for h in sorted(clips):
        samples, pause, data = clips[h]
        index += struct.pack("<III", h, at, samples | (pause // 10) << 24)
        body.append(data)
        at += len(data)
    with open(o.out, "wb") as f:
        f.write(struct.pack("<8sII48s", b"ORVOX1\0\0", len(clips), rate, o.label.encode()))
        f.write(index + struct.pack("<I", at) + b"".join(body))
    seconds = sum(c[0] for c in clips.values()) / rate
    print(f"{len(clips)} clips, {seconds / 60:.0f} minutes, {at / 1e6:.0f} MB")
    if o.report:
        with open(o.report, "w") as f:
            for r in sorted(report): f.write("%.2f\t%s\t%s\n" % r)


if __name__ == "__main__":
    main()
