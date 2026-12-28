# A release of the Sticky's firmware, for updates over the air (src/sys/update.h).
#   python3 tools/release.py build "What is new" ["A second line"] ["A third"]
#       from a clean, pushed main: builds it and writes build/release/<build>.bin and sticky.json
#   python3 tools/release.py publish
#       puts both where the service reads them (Workers KV, through wrangler in ../perch-cloud): the image first, and the
#       answer that offers it only once the image reads back the same. Every Sticky is offered it from then on.
# The version is PERCH_VERSION in src/sys/state.h, raised for every release: 1.0, 1.1, 1.2 when there is something new,
# 1.0.1 when it is small fixes. build stops when it is not above the one on offer. The build number, which is what a device compares, is the commit's place in main and only goes up.
import hashlib, json, os, re, subprocess, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); OUT = os.path.join(ROOT, "build", "release")
CLOUD = os.path.join(os.path.dirname(ROOT), "perch-cloud"); BOARD = "sticky"; SLOT = 0x7F0000
def git(*a): return subprocess.check_output(["git", *a], cwd=ROOT, text=True).strip()
def stop(s): sys.exit("release: " + s)
def kv(*a, **k): return subprocess.run(["npx", "wrangler", "kv", "key", *a, "--binding", "PERCH", "--remote"], cwd=CLOUD, stdin=subprocess.DEVNULL, **k)

def build(notes):
    if not 1 <= len(notes) <= 3 or any(not n or len(n.encode()) > 120 or not n.isprintable() for n in notes): stop("one to three lines of what is new, 120 bytes each at most")
    if git("rev-parse", "--abbrev-ref", "HEAD") != "main": stop("not on main")
    if git("status", "--porcelain", "--untracked-files=no"): stop("there are changes that are not committed")
    git("fetch", "-q", "origin")
    if git("rev-parse", "HEAD") != git("rev-parse", "origin/main"): stop("main is not what is pushed")
    n = int(git("rev-list", "--count", "HEAD")); version = re.search(r'#define PERCH_VERSION "([0-9.]+)"', open(os.path.join(ROOT, "src", "sys", "state.h")).read()).group(1)
    on = kv("get", f"fw:{BOARD}", stdout=subprocess.PIPE, stderr=subprocess.DEVNULL); num = lambda v: [int(x) for x in v.split(".")]
    if on.returncode: stop("what is on offer now could not be read")
    now = json.loads(on.stdout)
    if num(version) <= num(now["version"]): stop(f"{now['version']} (build {now['build']}) is on offer already: raise PERCH_VERSION above it and commit")
    subprocess.check_call(["pio", "run", "-s", "-e", "sticky"], cwd=ROOT)
    image = open(os.path.join(ROOT, ".pio", "build", "sticky", "firmware.bin"), "rb").read()
    if len(image) > SLOT: stop(f"{len(image)} bytes do not fit the {SLOT} of a slot")
    os.makedirs(OUT, exist_ok=True)
    for f in os.listdir(OUT): os.remove(os.path.join(OUT, f))
    with open(os.path.join(OUT, f"{n}.bin"), "wb") as f: f.write(image)
    m = {"board": BOARD, "build": n, "version": version, "size": len(image), "sha256": hashlib.sha256(image).hexdigest(), **{f"n{i + 1}": s for i, s in enumerate(notes)}}
    with open(os.path.join(OUT, BOARD + ".json"), "w") as f: json.dump(m, f, ensure_ascii=False)
    print(f"release: {version} build {n} ({git('rev-parse', '--short', 'HEAD')}), {len(image)} bytes, {(SLOT - len(image)) >> 10} KB to spare\n{json.dumps(m, ensure_ascii=False, indent=1)}")

def publish():
    path = os.path.join(OUT, BOARD + ".json")
    if not os.path.exists(path): stop("nothing built: run build first")
    m = json.load(open(path)); image = os.path.join(OUT, f"{m['build']}.bin"); name = f"fw:{BOARD}:{m['build']}"
    if hashlib.sha256(open(image, "rb").read()).hexdigest() != m["sha256"]: stop("the image is not the one built")
    if kv("put", name, "--path", image).returncode: stop("the image was not stored; nothing is offered")
    back = kv("get", name, stdout=subprocess.PIPE).stdout
    if hashlib.sha256(back).hexdigest() != m["sha256"]: stop("the stored image reads back differently; nothing is offered")
    if kv("put", f"fw:{BOARD}", "--path", path).returncode: stop("the image is stored but not offered")
    print(f"release: {m['version']} build {m['build']} is offered to every Sticky")

if __name__ == "__main__":
    a = sys.argv[1:]
    build(a[1:]) if a[:1] == ["build"] else publish() if a == ["publish"] else stop("build <what is new> ... | publish")
