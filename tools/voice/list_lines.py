"""Builds lines.cpp and returns every line to record as {key: sentence}."""
import glob, os, re, subprocess, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))


def fixed_speeches():
    """String literals inside speak(...) and ask(...) calls."""
    out = []
    for path in sorted(glob.glob(f"{ROOT}/src/*.cpp")):
        src = open(path, encoding="utf-8").read()
        for m in re.finditer(r"\b(?:speak|ask|voiceSayAll)\((.*?)\);", src, re.S):
            for lit in re.finditer(r'"(?:[^"\\]|\\.)*"(?:\s*"(?:[^"\\]|\\.)*")*', m[1]):
                text = "".join(re.findall(r'"((?:[^"\\]|\\.)*)"', lit[0])).strip()
                # Skip the bits that get glued to something variable.
                if re.match(r"[A-Z]", text) and re.search(r"[.!?]$", text):
                    out.append(text.replace("\\n", "|"))
    return out


def list_lines():
    names = open(f"{HERE}/names.txt").read().split()
    src = [p for p in glob.glob(f"{ROOT}/src/*.cpp") if os.path.basename(p) in
           ("texts.cpp", "astro.cpp", "deck.cpp", "speech.cpp", "store.cpp", "cities.cpp")]
    with tempfile.TemporaryDirectory() as tmp:
        subprocess.run(["g++", "-std=c++17", "-O2", "-w", f"-I{ROOT}/sim/mock", f"-I{ROOT}/include", f"-I{ROOT}/src",
                        f"{HERE}/lines.cpp", f"{HERE}/stubs.cpp", *src, "-o", f"{tmp}/lines"], check=True)
        run = subprocess.run([f"{tmp}/lines"], input="\n".join(fixed_speeches() + ["@names"] + names) + "\n",
                             capture_output=True, text=True)
    if run.returncode:
        raise SystemExit(run.stderr)
    return dict(l.split("\t", 1) for l in run.stdout.splitlines())


if __name__ == "__main__":
    for key, text in list_lines().items():
        print(f"{key}\t{text}")
