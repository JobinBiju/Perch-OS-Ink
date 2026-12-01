# Clickable simulator: runs build/sim behind a small local web page.
# Usage: python3 tools/simview.py [port]      then open http://127.0.0.1:8765
# Click, press and hold, or drag on the screen; the three buttons and the keyboard do the rest. State (settings,
# reading places) is kept in sim-data/flash/perch.cfg, like a device that is never wiped. Standard library only.
import http.server, json, os, subprocess, sys, threading

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SIM = os.path.join(ROOT, "build", "sim")
PNG = os.path.join(ROOT, "sim-out", "live.png")
PORT = int(sys.argv[1]) if len(sys.argv) > 1 else 8765
lock = threading.Lock(); proc = None

def start(rebuild=False):
    """(Re)start the simulator; returns its first status line, or a build error."""
    global proc
    if proc: proc.kill(); proc.wait()
    proc = None
    if rebuild or not os.path.exists(SIM):
        r = subprocess.run(["make", "build/sim"], cwd=ROOT, capture_output=True, text=True)
        if r.returncode: return {"error": (r.stdout + r.stderr)[-2000:]}
    os.makedirs(os.path.dirname(PNG), exist_ok=True)
    proc = subprocess.Popen([SIM, "-keep", "-serve", PNG], cwd=ROOT, stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, bufsize=1)
    return reply()

def reply():
    line = proc.stdout.readline().split()
    if not line: return {"error": "the simulator stopped"}
    if line[0] != "ok": return {"error": " ".join(line[1:])}
    return {"refresh": line[1], "w": int(line[2]), "h": int(line[3]), "rot": int(line[4])}

def command(cmd):
    if not proc or proc.poll() is not None: return {"error": "the simulator is not running; press Rebuild"}
    proc.stdin.write(cmd.replace("\n", " ") + "\n"); proc.stdin.flush()
    return reply()

PAGE = r"""<!doctype html><meta charset="utf-8"><title>Perch simulator</title>
<style>
  :root { color-scheme: light dark; --bg: #e9e7e2; --fg: #222; --case: #f7f6f3; --line: #c9c6bf; }
  @media (prefers-color-scheme: dark) { :root { --bg: #1b1b1d; --fg: #ddd; --case: #2a2a2d; --line: #444; } }
  body { margin: 0; background: var(--bg); color: var(--fg); font: 14px system-ui, sans-serif; display: flex; flex-direction: column; align-items: center; gap: 12px; padding: 16px; }
  #case { background: var(--case); border: 1px solid var(--line); border-radius: 20px; padding: 20px; display: inline-flex; flex-direction: column; gap: 12px; align-items: center; }
  #screen { display: block; image-rendering: pixelated; cursor: pointer; user-select: none; -webkit-user-drag: none; border: 1px solid var(--line); }
  #screen.flash { filter: invert(1); }
  .row { display: flex; gap: 8px; flex-wrap: wrap; justify-content: center; align-items: center; }
  button { font: inherit; padding: 6px 12px; border-radius: 8px; border: 1px solid var(--line); background: var(--case); color: inherit; cursor: pointer; }
  #status { min-height: 1.4em; } pre { max-width: 90vw; white-space: pre-wrap; color: #c33; margin: 0; }
  kbd { border: 1px solid var(--line); border-radius: 4px; padding: 0 4px; }
</style>
<div id="case">
  <div class="row"><button data-cmd="key:prev">Prev (Up)</button><button data-cmd="key:select">Select (AI)</button><button data-cmd="key:next">Next (Down)</button></div>
  <img id="screen" alt="screen" draggable="false">
</div>
<div class="row">
  <button id="turnL">Turn left</button><button id="turnR">Turn right</button>
  <button data-cmd="tick">+1 minute</button><button id="zoom"></button><button id="rebuild">Rebuild and restart</button>
</div>
<div id="status"></div><pre id="error"></pre>
<div>Click to tap, hold to long-press, drag to swipe. Keys: <kbd>&larr;</kbd> <kbd>&uarr;</kbd> Prev, <kbd>&rarr;</kbd> <kbd>&darr;</kbd> Next, <kbd>Enter</kbd> Select, <kbd>R</kbd> turn, <kbd>T</kbd> +1 minute.</div>
<script>
const img = document.getElementById("screen"), statusEl = document.getElementById("status"), errorEl = document.getElementById("error");
let rot = 0, size = {w: 800, h: 480}, n = 0;
const NAMES = {none: "no refresh (nothing changed)", fast: "fast partial refresh", text: "partial refresh", full: "full refresh", grey: "grey full refresh"};
function show(r, cmd) {
  if (r.error) { errorEl.textContent = r.error; return; }
  errorEl.textContent = ""; size = {w: r.w, h: r.h}; rot = r.rot;
  img.src = "/screen.png?" + (++n); fit();
  statusEl.textContent = (cmd ? cmd + "  →  " : "") + (NAMES[r.refresh] || r.refresh);
  if (r.refresh === "full" || r.refresh === "grey") { img.classList.add("flash"); setTimeout(() => img.classList.remove("flash"), 160); }
}
// A panel pixel is drawn on a whole number of screen pixels, never resampled. At 1 the picture is close to the real
// size of the 3.97" panel on a high-density display, and as sharp as the glass; at 2 it is enlarged, and looks coarser.
let zoom = 1; try { zoom = +localStorage.getItem("zoom") || 1; } catch (e) {}
const zoomEl = document.getElementById("zoom");
function fit() {
  const k = zoom / devicePixelRatio; img.style.width = size.w * k + "px"; img.style.height = size.h * k + "px";
  zoomEl.textContent = zoom === 1 ? "Enlarge" : "Actual size";
}
zoomEl.onclick = () => { zoom = zoom === 1 ? 2 : 1; try { localStorage.setItem("zoom", zoom); } catch (e) {} fit(); };
let queue = Promise.resolve();   // commands run one after another, in the order they were made
function send(cmd, path = "/cmd") {
  queue = queue.then(async () => {
    try { const r = await fetch(path, {method: "POST", body: cmd}); show(await r.json(), cmd); } catch (e) { errorEl.textContent = "The simulator server is not reachable."; }
  });
}
function point(e) { const b = img.getBoundingClientRect(); return [Math.round((e.clientX - b.left) / b.width * size.w), Math.round((e.clientY - b.top) / b.height * size.h)]; }
let down = null;
img.addEventListener("pointerdown", e => { down = {p: point(e), t: performance.now()}; img.setPointerCapture(e.pointerId); e.preventDefault(); });
img.addEventListener("pointerup", e => {
  if (!down) return; const [x1, y1] = point(e), [x0, y0] = down.p, ms = Math.round(performance.now() - down.t); down = null;
  send(`touch:${x0},${y0},${x1},${y1},${ms}`);
});
document.querySelectorAll("button[data-cmd]").forEach(b => b.onclick = () => send(b.dataset.cmd));
function turn(d) { queue = queue.then(() => send("rot:" + (rot + d + 4) % 4)); }   // from the rotation the simulator last reported
document.getElementById("turnL").onclick = () => turn(-1);
document.getElementById("turnR").onclick = () => turn(1);
document.getElementById("rebuild").onclick = () => send("", "/restart");
addEventListener("keydown", e => {
  const k = {ArrowLeft: "key:prev", ArrowUp: "key:prev", ArrowRight: "key:next", ArrowDown: "key:next", Enter: "key:select", t: "tick"}[e.key];
  if (k) { e.preventDefault(); send(k); } else if (e.key === "r") turn(1);
});
fetch("/state").then(r => r.json()).then(r => show(r));
</script>"""

class Handler(http.server.BaseHTTPRequestHandler):
    def log_message(self, *a): pass
    def out(self, code, ctype, body):
        self.send_response(code); self.send_header("Content-Type", ctype); self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store"); self.end_headers(); self.wfile.write(body)
    def do_GET(self):
        path = self.path.split("?")[0]
        if path == "/": self.out(200, "text/html; charset=utf-8", PAGE.encode())
        elif path == "/screen.png" and os.path.exists(PNG):
            with open(PNG, "rb") as f: self.out(200, "image/png", f.read())
        elif path == "/state":
            with lock: self.out(200, "application/json", json.dumps(last).encode())
        else: self.out(404, "text/plain", b"not found")
    def do_POST(self):
        global last
        body = self.rfile.read(int(self.headers.get("Content-Length", 0))).decode().strip()
        with lock:
            r = start(rebuild=True) if self.path == "/restart" else command(body)
            if "error" not in r: last = dict(r, refresh="none")
        self.out(200, "application/json", json.dumps(r).encode())

last = start()
if "error" in last: sys.exit("simview: " + last["error"])
print(f"Perch simulator at http://127.0.0.1:{PORT}  (Ctrl+C to stop)")
try: http.server.ThreadingHTTPServer(("127.0.0.1", PORT), Handler).serve_forever()
except KeyboardInterrupt: pass
finally:
    if proc: proc.kill()
