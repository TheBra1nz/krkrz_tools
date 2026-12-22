#!/usr/bin/env python3
"""ツールの動作の記録と比較 (CLI の出力・終了コード・できたファイル、画面用 API の応答)

  python tests/baseline.py record  --tools=<exe のあるフォルダ> --out=<記録.json> [--work=<作業フォルダ>] [--engine=<吉里吉里の exe>]
  python tests/baseline.py compare <記録A.json> <記録B.json>

画面や共通の枠を直したときに、CLI の動作が変わっていないことを確かめるためのもの。
素材はすべてこのスクリプトが作業フォルダの中に作る (PSD だけは external/psdparse の試験用データを使う)。
作業フォルダの場所は出力に出るので、比べる 2 つの記録は同じ --work で取ること。

毎回変わるもの (乱数を使う鍵と署名、更新時刻の端数) は伏せて記録する。
API は appserve の画面を持つツールだけが対象 (持たないものは «api» の記録が無い)。
"""
import argparse, hashlib, json, math, os, re, shutil, socket, struct, subprocess, sys, time
import urllib.error, urllib.request, zlib
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
TOOLS = ["krkrcheck", "krkrsign", "krkrxp3", "krkraudio", "krkrimg", "krkrloop", "krkrrelease"]
EXE = ".exe" if os.name == "nt" else ""
MTIME = 1700000000.5   # 秒の境目を避ける


# ---- 素材 -------------------------------------------------------------------
def wav(path, seconds=1.0, rate=44100, ch=2):
    n = int(seconds * rate)
    data = b"".join(struct.pack("<h", int(9000 * math.sin(i * 440 * 2 * math.pi / rate) * (1 if c else 0.5)))
                    for i in range(n) for c in range(ch))
    path.write_bytes(b"RIFF" + struct.pack("<I", 36 + len(data)) + b"WAVEfmt " +
                     struct.pack("<IHHIIHH", 16, 1, ch, rate, rate * ch * 2, ch * 2, 16) +
                     b"data" + struct.pack("<I", len(data)) + data)


def png(path, w, h, alpha):
    rows = bytearray()
    for y in range(h):
        rows.append(0)
        for x in range(w):
            rows += bytes((x * 255 // w, y * 255 // h, (x ^ y) & 255))
            if alpha:
                rows.append(min(255, x * 512 // w))
    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6 if alpha else 2, 0, 0, 0)) +
                     chunk(b"IDAT", zlib.compress(bytes(rows), 9)) + chunk(b"IEND", b""))


def tree(d):
    (d / "scenario").mkdir(parents=True)
    (d / "scenario/最初.ks").write_text("*start\n最初の行[l]\n" * 200, encoding="utf-8")
    (d / "startup.tjs").write_text("Debug.message('hello');\n" * 50, encoding="utf-8")
    (d / "copy.tjs").write_text("Debug.message('hello');\n" * 50, encoding="utf-8")
    (d / "picture.png").write_bytes(bytes(i * 7 & 255 for i in range(5000)))
    (d / "読む.txt").write_text("x" * 3000, encoding="utf-8")


# ---- 実行と記録 --------------------------------------------------------------
PEM = re.compile(r"-----BEGIN [A-Z ]+-----.*?-----END [A-Z ]+-----", re.S)


def digest(b):
    if b.startswith(b"OggS"):   # ページの通し番号 (乱数) と CRC を 0 にしてから見る
        b, i = bytearray(b), 0
        while b[i:i + 4] == b"OggS":
            n = b[i + 26]
            size = 27 + n + sum(b[i + 27:i + 27 + n])
            b[i + 14:i + 18] = b[i + 22:i + 26] = bytes(4)
            i += size
    return f"{len(b)} {hashlib.sha256(b).hexdigest()[:24]}"


def mask(s):
    s = s.replace("\r\n", "\n")
    s = PEM.sub("<PEM>", s)
    s = re.sub(r"\\r\\n", r"\\n", s)
    return re.sub(r'("mtime": ?)(\d+)\d{3}', r"\1\2xxx", s)


class Rec:
    def __init__(self, tool, exe, work, api):
        self.tool, self.exe, self.dir, self.api_on = tool, exe, work, api
        self.out = {}
        self.port = None

    def files(self, random=()):
        r = {}
        for p in sorted(self.dir.rglob("*")):
            if p.is_file():
                rel = p.relative_to(self.dir).as_posix()
                b = p.read_bytes()
                # 乱数の入るものは大きさだけ、鍵は有無だけを見る
                if b.startswith(b"-----BEGIN"):
                    r[rel] = "PEM"
                else:
                    r[rel] = f"{len(b)} random" if rel.endswith(".sig") or rel in random else digest(b)
        return r

    def cli(self, name, *args, random=()):
        before = self.files(random)
        p = subprocess.run([str(self.exe), *map(str, args)], cwd=self.dir, capture_output=True, timeout=120,
                           stdin=subprocess.DEVNULL)
        after = self.files(random)
        self.out["cli:" + name] = {
            "args": [str(a) for a in args], "code": p.returncode,
            "stdout": mask(p.stdout.decode("utf-8", "backslashreplace")),
            "stderr": mask(p.stderr.decode("utf-8", "backslashreplace")),
            "files": {k: v for k, v in after.items() if before.get(k) != v},
        }
        return p

    def __enter__(self):
        with socket.socket() as s:
            s.bind(("127.0.0.1", 0))
            self.port = s.getsockname()[1]
        self.proc = subprocess.Popen(
            [str(self.exe), "--no-browser", f"--port={self.port}", "--no-token", "--idle-timeout=0", "--log-level=off"],
            cwd=self.dir, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        for _ in range(100):
            try:
                self.http("/api/app/info")
                break
            except OSError:
                time.sleep(0.05)
        return self

    def __exit__(self, *a):
        self.proc.kill()   # 自分が起動したものだけを止める
        self.proc.wait()

    def http(self, path, body=None):
        req = urllib.request.Request(f"http://127.0.0.1:{self.port}{path}",
                                     data=None if body is None else json.dumps(body).encode(),
                                     headers={"Content-Type": "application/json"})
        try:
            with urllib.request.urlopen(req, timeout=60) as r:
                return r.status, r.read()
        except urllib.error.HTTPError as e:
            return e.code, e.read()

    def api(self, name, path, body=None, job=False, random=()):
        before = self.files(random)
        code, raw = self.http(path, body)
        if job and code == 200:
            while True:
                code, raw = self.http("/api/job")
                if json.loads(raw)["state"] != "running":
                    break
                time.sleep(0.02)
        after = self.files(random)
        text = raw.decode("utf-8", "replace") if len(raw) < 100000 else f"{len(raw)} {hashlib.sha256(raw).hexdigest()[:24]}"
        self.out["api:" + name] = {"path": path, "code": code, "body": mask(text),
                                   "files": {k: v for k, v in after.items() if before.get(k) != v}}


def stamp(d):
    for p in [*d.rglob("*"), d]:
        os.utime(p, (MTIME, MTIME))


# ---- ツールごとの項目 ----------------------------------------------------------
def common(r):
    r.cli("version", "--version")
    r.cli("unknown-option", "--cli", "--no-such-option")
    r.cli("no-args", "--cli")


def do_check(r, signer):
    d = r.dir / "game"
    tree(d)
    def sign(*a):
        subprocess.run([str(signer), "--cli", *a], cwd=r.dir, check=True, capture_output=True)
    sign("keygen", "--public=pub.txt", "--private=priv.txt")
    sign("sign", "--key=priv.txt", "game/startup.tjs", "game/scenario/最初.ks", "game/picture.png")
    pub = (r.dir / "pub.txt").read_text()
    ini = "[message]\ncaption=確認ツール\nnotice=一行目[cr]二行目\n\n" + pub
    (r.dir / "u8.ini").write_text(ini, encoding="utf-8")
    (r.dir / "sjis.ini").write_bytes(ini.encode("cp932"))
    stamp(d)
    common(r)
    r.cli("nokey", "--cli", "game")
    r.cli("ok", "--cli", "game", "--key=pub.txt", "--quiet")
    r.cli("ok-progress-piped", "--cli", "game", "--key=pub.txt")
    r.cli("json", "--cli", "game", "--key=u8.ini", "--json", "--quiet")
    r.cli("tsv", "--cli", "game", "--key=sjis.ini", "--tsv", "--quiet")
    r.cli("badkey", "--cli", "game", "--key=game/startup.tjs", "--quiet", "--json")
    r.cli("nofolder", "--cli", "none", "--key=pub.txt", "--quiet")
    with (d / "startup.tjs").open("ab") as f:
        f.write(b"!")
    stamp(d)
    r.cli("broken", "--cli", "game", "--key=pub.txt", "--quiet", "--json")
    # 実行ファイル名を変えて同じ名前の .ini を置く (配布の形)
    renamed = r.dir / ("確認" + EXE)
    shutil.copy(r.exe, renamed)
    shutil.copy(r.dir / "sjis.ini", r.dir / "確認.ini")
    orig, r.exe = r.exe, renamed
    r.cli("renamed", "--cli", "game", "--quiet")
    if r.api_on:
        with r:
            r.api("config", "/api/check/config")
            r.api("start", "/api/check/start", {"root": str(d)}, job=True)
            r.api("tsv", "/api/check/report.tsv")
    r.exe = orig
    renamed.unlink()


def do_sign(r, _):
    tree(r.dir / "d")
    common(r)
    r.cli("keygen", "--cli", "keygen")
    r.cli("keygen-exists", "--cli", "keygen")
    r.cli("keygen-2048", "--cli", "keygen", "--bits=2048", "--public=p2.txt", "--private=s2.txt", "--quiet")
    r.cli("keygen-badbits", "--cli", "keygen", "--bits=12", "--public=p3.txt", "--private=s3.txt")
    r.cli("sign", "--cli", "sign", "--key=private.txt", "d/startup.tjs", "d/読む.txt", "d/none", "--quiet")
    r.cli("sign-json", "--cli", "sign", "--key=private.txt", "d/copy.tjs", "--json", "--quiet")
    r.cli("verify", "--cli", "verify", "--key=public.txt", "d/startup.tjs", "d/読む.txt", "d/picture.png", "--quiet")
    with (r.dir / "d/startup.tjs").open("ab") as f:
        f.write(b"!")
    r.cli("verify-broken", "--cli", "verify", "--key=public.txt", "d/startup.tjs", "d/copy.tjs", "--quiet", "--json")
    r.cli("nokey", "--cli", "sign", "d/copy.tjs")
    r.cli("badcmd", "--cli", "what")
    if r.api_on:
        with r:
            r.api("keygen", "/api/sign/keygen", {"bits": 1024})
            r.api("sign", "/api/sign/sign", {"files": ["d/startup.tjs"], "keyFile": "private.txt"}, job=True)
            r.api("verify", "/api/sign/verify", {"files": ["d/startup.tjs", "d/none"], "keyFile": "public.txt"}, job=True)


def do_xp3(r, _):
    tree(r.dir / "data")
    common(r)
    r.cli("pack", "--cli", "pack", "data", "--quiet")
    r.cli("pack-opts", "--cli", "pack", "data", "--out=b.xp3", "--protect", "--no-compress-index", "--no-size-limit",
          "--save-rpf=b.rpf", "--quiet", "--json")
    r.cli("pack-rpf", "--cli", "pack", "data", "--out=c.xp3", "--rpf=b.rpf", "--size-limit=1", "--quiet")
    r.cli("list", "--cli", "list", "data.xp3")
    r.cli("list-json", "--cli", "list", "b.xp3", "--json")
    r.cli("extract", "--cli", "extract", "data.xp3", "--out=ex", "--quiet")
    r.cli("extract-protected", "--cli", "extract", "b.xp3", "--out=ex2", "--quiet", "--json")
    r.cli("verify", "--cli", "verify", "data.xp3", "--quiet")
    b = bytearray((r.dir / "data.xp3").read_bytes())
    b[200] ^= 0xFF
    (r.dir / "bad.xp3").write_bytes(b)
    r.cli("verify-bad", "--cli", "verify", "bad.xp3", "--quiet")
    r.cli("notxp3", "--cli", "list", "data/startup.tjs")
    if r.api_on:
        with r:
            r.api("scan", "/api/xp3/scan", {"dir": "data"})
            r.api("pack", "/api/xp3/pack", {"dir": "data", "out": "g.xp3", "actions": {".tjs": "compress", ".ks": "compress",
                  ".png": "store", ".txt": "discard"}, "protect": False, "limitKB": 1024}, job=True)
            r.api("list", "/api/xp3/list", {"file": "g.xp3"})
            r.api("verify", "/api/xp3/verify", {"file": "g.xp3"}, job=True)
            r.api("extract", "/api/xp3/extract", {"file": "g.xp3", "dir": "gex"}, job=True)


SLI = "#2.00\nLink { From=40000; To=10000; Smooth=True; Condition=no; RefValue=0; CondVar=0; }\nLabel { Position=5000; Name='ここ'; }\n"


def do_audio(r, _):
    wav(r.dir / "音.wav")
    (r.dir / "音.wav.sli").write_text(SLI, encoding="utf-8")
    common(r)
    r.cli("info", "--cli", "info", "音.wav", "none.wav")
    r.cli("to-ogg", "--cli", "convert", "音.wav", "--to=ogg", "--out=o", "--quiet")
    r.cli("to-opus", "--cli", "convert", "音.wav", "--to=opus", "--out=o", "--bitrate=96", "--quiet", "--json")
    r.cli("to-wav", "--cli", "convert", "o/音.opus", "--to=wav", "--bits=24", "--gain=-3", "--out=w", "--quiet")
    r.cli("normalize", "--cli", "convert", "音.wav", "--to=ogg", "--normalize=-20", "--replaygain", "--out=n", "--quiet", "--json")
    r.cli("exists", "--cli", "convert", "音.wav", "--to=ogg", "--out=o", "--quiet")
    r.cli("info-json", "--cli", "info", "o/音.ogg", "o/音.opus", "--json")
    r.cli("loudness", "--cli", "loudness", "音.wav", "--quiet")
    r.cli("lipsync", "--cli", "lipsync", "音.wav", "--fps=10")
    r.cli("lipsync-csv", "--cli", "lipsync", "音.wav", "--fps=10", "--format=csv", "--out=l.csv")
    if r.api_on:
        with r:
            r.api("info", "/api/audio/info", {"files": ["音.wav", "none"]})
            r.api("convert", "/api/audio/run", {"files": ["音.wav"], "mode": "convert", "to": "ogg", "outDir": "a", "gain": 2}, job=True)
            r.api("loudness", "/api/audio/run", {"files": ["音.wav"], "mode": "loudness"}, job=True)
            r.api("lipsync", "/api/audio/lipsync", {"file": "音.wav", "fps": 5, "format": "csv"})


def do_img(r, _):
    png(r.dir / "絵.png", 61, 47, False)
    png(r.dir / "alpha.png", 64, 40, True)
    psd = ROOT / "external/psdparse/tests/data/duosample.psd"
    shutil.copy(psd, r.dir / "p.psd")
    common(r)
    r.cli("info", "--cli", "info", "絵.png", "alpha.png", "p.psd", "none.png")
    r.cli("info-json", "--cli", "info", "alpha.png", "p.psd", "--json")
    r.cli("convert", "--cli", "convert", "絵.png", "alpha.png", "p.psd", "--out=a", "--quiet")
    r.cli("tlg6", "--cli", "convert", "絵.png", "alpha.png", "--opaque=tlg6", "--alpha=tlg6", "--transparent=expand2", "--out=b", "--quiet", "--json")
    r.cli("sep", "--cli", "convert", "絵.png", "alpha.png", "--opaque=jpg", "--alpha=sep", "--sep-mask=png", "--quality=80", "--out=c", "--quiet")
    r.cli("back", "--cli", "convert", "a/alpha.tlg", "a/絵.tlg", "--opaque=png", "--alpha=png", "--addalpha", "--out=d", "--quiet")
    r.cli("layers", "--cli", "layers", "p.psd", "--hidden", "--out=e", "--quiet")
    r.cli("badopt", "--cli", "convert", "絵.png", "--opaque=gif")
    if r.api_on:
        with r:
            r.api("info", "/api/image/info", {"files": ["絵.png", "alpha.png", "none"]})
            r.api("convert", "/api/image/run", {"files": ["絵.png", "alpha.png"], "mode": "convert", "opaque": "bmp", "alpha": "tlg5",
                  "outDir": "g"}, job=True)
            r.api("layers", "/api/image/run", {"files": ["p.psd"], "mode": "layers", "layerFormat": "tlg5", "outDir": "gl"}, job=True)


def do_loop(r, _):
    wav(r.dir / "曲.wav")
    (r.dir / "曲.wav.sli").write_text(SLI, encoding="utf-8")
    wav(r.dir / "b.wav", 0.2)
    (r.dir / "b.wav.sli").write_text(SLI, encoding="utf-8")   # 音声の範囲の外
    common(r)
    r.cli("info", "--cli", "info", "曲.wav", "none")
    r.cli("info-json", "--cli", "info", "曲.wav", "b.wav", "--json")
    r.cli("check", "--cli", "check", "曲.wav")
    r.cli("check-bad", "--cli", "check", "b.wav")
    if r.api_on:
        with r:
            r.api("open", "/api/loop/open", {"file": "曲.wav"})
            r.api("pcm", "/api/loop/pcm")
            r.api("save", "/api/loop/save", {"file": "b.wav", "links": [{"from": 3000, "to": 100, "smooth": False,
                  "condition": "no", "refValue": 0, "condVar": 0}], "labels": [], "frames": 8820})


def do_release(r, _):
    engine = r.engine
    shutil.copy(engine, r.dir / "engine.exe")
    tree(r.dir / "data")
    common(r)
    r.cli("info", "--cli", "info", "engine.exe")
    r.cli("info-json", "--cli", "info", "engine.exe", "--json")
    r.cli("template", "--cli", "template", "r.json", "--exe=engine.exe")
    s = json.loads((r.dir / "r.json").read_text(encoding="utf-8"))
    s["version"]["ProductName"] = "試験"
    s["options"] += "-loglevel=info\n"
    (r.dir / "r.json").write_text(json.dumps(s, ensure_ascii=False), encoding="utf-8")
    r.cli("run", "--cli", "run", "r.json", "--quiet")
    r.cli("run-exists", "--cli", "run", "r.json", "--quiet")
    r.cli("run-json", "--cli", "run", "r.json", "--force", "--json", "--quiet")
    if r.api_on:
        with r:
            r.api("inspect", "/api/release/inspect", {"exe": "engine.exe"})
            r.api("load", "/api/release/load", {"file": "r.json"})
            r.api("run", "/api/release/run", {"settings": {**s, "output": "g/game.exe"}, "base": str(r.dir), "force": True}, job=True)


JOBS = dict(zip(TOOLS, [do_check, do_sign, do_xp3, do_audio, do_img, do_loop, do_release]))


def record(a):
    work = Path(a.work).resolve()
    mark = work / ".krt-baseline"
    if work.exists():
        if any(work.iterdir()) and not mark.exists():
            sys.exit(f"作業フォルダが空でない: {work}")
        shutil.rmtree(work)
    (work / "bin").mkdir(parents=True)
    mark.touch()
    src = Path(a.tools).resolve()
    exes = {}
    for t in TOOLS:
        hits = [p for p in [src / (t + EXE), *src.glob(f"tools/*/Release/{t}{EXE}")] if p.exists()]
        if hits:
            exes[t] = Path(shutil.copy(hits[0], work / "bin"))
    def one(t):
        if t == "krkrrelease" and not a.engine:
            return t, {}
        d = work / t
        d.mkdir()
        # 画面が appserve のものは --help に --port が出る
        h = subprocess.run([str(exes[t]), "--help"], capture_output=True).stdout.decode("utf-8", "replace")
        r = Rec(t, exes[t], d, "--port=" in h)
        r.engine = a.engine
        JOBS[t](r, exes.get("krkrsign"))
        return t, r.out
    with ThreadPoolExecutor(4) as ex:
        res = dict(ex.map(one, exes))
    if not any(res.values()):
        sys.exit(f"ツールの exe が見つからない: {src}")
    Path(a.out).write_text(json.dumps(res, ensure_ascii=False, indent=1, sort_keys=True), encoding="utf-8", newline="\n")
    print(f"{a.out}: " + ", ".join(f"{t} {len(v)}" for t, v in res.items()))


def compare(a):
    A, B = (json.loads(Path(p).read_text(encoding="utf-8")) for p in (a.a, a.b))
    bad = same = 0
    missing = []
    for t in sorted(set(A) | set(B)):
        for k in sorted(set(A.get(t, {})) | set(B.get(t, {}))):
            x, y = A.get(t, {}).get(k), B.get(t, {}).get(k)
            if x is None or y is None:
                missing.append(f"{t} {k} ({'A' if x is None else 'B'} に無い)")
            elif x == y:
                same += 1
            else:
                bad += 1
                for f in x:
                    if x[f] != y.get(f):
                        print(f"[違う] {t} {k} {f}\n  A: {str(x[f])[:600]}\n  B: {str(y.get(f))[:600]}")
    print(f"一致 {same} / 違う {bad} / 片方だけ {len(missing)}")
    for m in missing:
        print("  " + m)
    return 1 if bad else 0


def main():
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd", required=True)
    r = sub.add_parser("record")
    r.add_argument("--tools", required=True)
    r.add_argument("--out", required=True)
    r.add_argument("--work", default=str(ROOT / "build/baseline_work"))
    r.add_argument("--engine")
    c = sub.add_parser("compare")
    c.add_argument("a")
    c.add_argument("b")
    a = ap.parse_args()
    sys.stdout.reconfigure(encoding="utf-8")
    return record(a) if a.cmd == "record" else compare(a)


if __name__ == "__main__":
    sys.exit(main())
