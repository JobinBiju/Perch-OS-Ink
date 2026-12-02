#!/usr/bin/env python3
# One-time Spotify sign-in for a Perch on USB (PKCE: a client id, no secret).
#   python tools/spotify_link.py <client id> [serial port]
# Make an app at developer.spotify.com/dashboard with the redirect URI http://127.0.0.1:8888/callback and pass its
# Client ID. This opens Spotify's consent page in your browser, catches the redirect on 127.0.0.1:8888, exchanges the
# code for a refresh token and sends both to the board as the serial lines "spc <id>" and "sp <token>". Opening the
# port restarts an Ink board, so the lines are sent once it says it is ready. Needs pyserial (PlatformIO's Python has it).
import base64, glob, hashlib, json, secrets, sys, time, urllib.parse, urllib.request, webbrowser
from http.server import HTTPServer, BaseHTTPRequestHandler

if len(sys.argv) < 2: sys.exit(__doc__ or "usage: spotify_link.py <client id> [serial port]")
CLIENT_ID = sys.argv[1]
ports = [sys.argv[2]] if len(sys.argv) > 2 else glob.glob("/dev/cu.usbmodem*")
if len(ports) != 1: sys.exit("Plug in one board, or name its port: found %s" % (ports or "none"))
REDIRECT = "http://127.0.0.1:8888/callback"
SCOPES = "user-read-playback-state user-modify-playback-state user-read-currently-playing"

verifier = base64.urlsafe_b64encode(secrets.token_bytes(64)).rstrip(b"=").decode()
challenge = base64.urlsafe_b64encode(hashlib.sha256(verifier.encode()).digest()).rstrip(b"=").decode()
url = "https://accounts.spotify.com/authorize?" + urllib.parse.urlencode({
    "client_id": CLIENT_ID, "response_type": "code", "redirect_uri": REDIRECT, "scope": SCOPES,
    "code_challenge_method": "S256", "code_challenge": challenge})

code = None
class Handler(BaseHTTPRequestHandler):
    def do_GET(self):
        global code
        q = urllib.parse.parse_qs(urllib.parse.urlparse(self.path).query)
        code = q.get("code", [None])[0]
        self.send_response(200); self.end_headers()
        self.wfile.write(b"<h2>Perch: Spotify linked. You can close this tab.</h2>" if code else b"<h2>Sign-in failed.</h2>")
    def log_message(self, *a): pass

print("Opening Spotify's sign-in page in your browser...")
webbrowser.open(url)
server = HTTPServer(("127.0.0.1", 8888), Handler)
while code is None: server.handle_request()

data = urllib.parse.urlencode({"client_id": CLIENT_ID, "grant_type": "authorization_code", "code": code,
                               "redirect_uri": REDIRECT, "code_verifier": verifier}).encode()
token = json.load(urllib.request.urlopen(urllib.request.Request("https://accounts.spotify.com/api/token", data)))["refresh_token"]

import serial
s = serial.Serial(ports[0], 115200, timeout=0.2)
print("Signed in. Waiting for the board on %s..." % ports[0])
def read():   # a hiccup on the port (the board restarting, another program looking) is not the end of it
    try: return s.read(4096)
    except serial.SerialException: time.sleep(0.2); return b""
deadline, seen = time.time() + 20, b""
while time.time() < deadline and b"ready" not in seen: seen += read()   # an Ink board restarts when the port opens
time.sleep(0.5)
def say(line, want):   # send a line and wait for the board's answer to it; the token itself is never printed
    for attempt in range(3):
        try: s.write((line + "\n").encode())
        except serial.SerialException: time.sleep(0.5); continue
        got, end = b"", time.time() + 4
        while time.time() < end and want not in got: got += read()
        if want in got: return True
    return False
ok = say("spc " + CLIENT_ID, b"client id saved") and say("sp " + token, b"spotify: linked")
print("The board says: linked. Open Spotify on it." if ok else "The board did not confirm the sign-in. Check the port and run this again.")
