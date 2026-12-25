"""Connects to every station in src/stations.h the way the radio does and checks
that MP3 audio really arrives. Also checks the station search service.
Usage: python3 tools/check_stations.py    (exit code 1 if anything failed)"""
import concurrent.futures as cf
import pathlib
import re
import socket
import sys
import time
import urllib.parse

RATES = {3: [44100, 48000, 32000], 2: [22050, 24000, 16000], 0: [11025, 12000, 8000]}
V1 = [0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320]
V2 = [0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160]


def http_get(url, limit, hops=4):
    p = urllib.parse.urlsplit(url)
    if p.scheme != "http":
        raise ValueError("needs https: " + url)
    path = (p.path or "/") + ("?" + p.query if p.query else "")
    s = socket.create_connection((p.hostname, p.port or 80), 10)
    s.settimeout(10)
    s.sendall(f"GET {path} HTTP/1.0\r\nHost: {p.hostname}\r\nUser-Agent: CYDRadio/1.0\r\n"
              "Accept: */*\r\nIcy-MetaData: 1\r\nConnection: close\r\n\r\n".encode())
    data, t0 = b"", time.time()
    while len(data) < limit and time.time() - t0 < 20:
        d = s.recv(8192)
        if not d:
            break
        data += d
    s.close()
    head, _, body = data.partition(b"\r\n\r\n")
    lines = head.decode("latin1").split("\r\n")
    code = int(lines[0].split()[1])
    hdr = {k.lower(): v.strip() for k, _, v in (l.partition(":") for l in lines[1:])}
    if code in (301, 302, 303, 307, 308) and hops:
        return http_get(urllib.parse.urljoin(url, hdr["location"]), limit, hops - 1)
    if code != 200:
        raise ValueError(f"HTTP {code}")
    return hdr, body, time.time() - t0


def frame(b, i):
    """(length, kbps, rate) of the layer III frame at i, or None"""
    if i + 4 > len(b) or b[i] != 255 or b[i + 1] & 0xE0 != 0xE0:
        return None
    ver, layer = b[i + 1] >> 3 & 3, b[i + 1] >> 1 & 3
    br, sr = b[i + 2] >> 4, b[i + 2] >> 2 & 3
    if ver == 1 or layer != 1 or br in (0, 15) or sr == 3:
        return None
    kbps, rate = (V1 if ver == 3 else V2)[br], RATES[ver][sr]
    return (144 if ver == 3 else 72) * kbps * 1000 // rate + (b[i + 2] >> 1 & 1), kbps, rate


def check(st):
    name, url = st
    try:
        hdr, body, secs = http_get(url, 40000)
        for i in range(len(body)):
            j, n, f = i, 0, None
            while n < 4 and (g := frame(body, j)):
                f, j, n = g, j + g[0], n + 1
            if n == 4:
                return True, f"{name:18} ok   {f[1]}k {f[2]} Hz, metaint {hdr.get('icy-metaint', '-')}, {len(body)} B in {secs:.1f}s"
        return False, f"{name:18} FAIL no MP3 frames, type {hdr.get('content-type')}, {len(body)} B"
    except Exception as e:
        return False, f"{name:18} FAIL {type(e).__name__}: {e}"


def search():
    path = "/m3u/stations/search?name=jazz&codec=MP3&is_https=false&hidebroken=true&order=clickcount&reverse=true&limit=40"
    for host in ("all.api.radio-browser.info", "de1.api.radio-browser.info", "de2.api.radio-browser.info"):
        try:
            _, body, _ = http_get("http://" + host + path, 60000)
            print(body[:300].decode("utf8", "replace"))
            n = len(re.findall(rb"^http://", body, re.M))
            print(f"search via {host}: {n} stations")
            if n:
                return True
        except Exception as e:
            print(f"search via {host}: FAIL {e}")
    return False


src = (pathlib.Path(__file__).parent.parent / "src/stations.h").read_text()
stations = [(m[0], m[2]) for m in re.findall(r'\{"([^"]+)", "([^"]+)", "([^"]+)"\}', src)]
with cf.ThreadPoolExecutor(8) as ex:
    res = list(ex.map(check, stations))
print("\n".join(r[1] for r in res))
sys.exit(0 if search() and all(r[0] for r in res) else 1)
