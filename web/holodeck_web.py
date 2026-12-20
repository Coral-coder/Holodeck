#!/usr/bin/env python3
"""Holodeck control page: serves the phone/computer control UI on the local network.

Pairing: the projection shows a QR code with a one-time-per-device link carrying the
token; scanning it stores a cookie, so nobody else on the network can change the show."""
import http.server, json, os, re, secrets, shutil, socket, subprocess, sys, threading, time, urllib.parse
from http import HTTPStatus

DATA = os.environ.get("HOLODECK_DATA", "/var/lib/holodeck")
RUN = os.environ.get("HOLODECK_RUN", "/run/holodeck")
SHARE = os.environ.get("HOLODECK_SHARE_DIR", "/usr/share/holodeck")
PORT = int(os.environ.get("HOLODECK_PORT", "80"))
CONFIG = os.path.join(DATA, "config.json")
VIDEOS = os.path.join(DATA, "media", "videos")
PHOTOS = os.path.join(DATA, "media", "photos")
TOKEN_FILE = os.path.join(DATA, "token")
CTL = ("127.0.0.1", 47100)
REPO = os.environ.get("HOLODECK_REPO", "Coral-coder/holodeck")
UPDATE_DIR = os.path.join(DATA, "update")
UPDATE_STATE = {"checked": 0, "latest": None, "state": "idle", "error": None}
UPDATE_CACHE = {"etag": None, "release": None}
UPDATE_EVERY = 60
MAX_VIDEO = 1024 * 1024 * 1024
MAX_PHOTO = 12 * 1024 * 1024
MAX_PHOTOS = 16
VIDEO_EXT = {".mp4", ".mov", ".m4v", ".mkv", ".webm", ".avi"}
PHOTO_EXT = {".jpg", ".jpeg", ".png"}
SCENES = [("tree", "Christmas tree"), ("flakes", "Snowflakes"), ("fireworks", "Fireworks")]
TREE_STYLES = [("auto", "Theme's pick"), ("fir", "Fir"), ("snowy", "Snowy fir"), ("neon", "Neon"), ("matrix", "Matrix code"), ("lights", "Lights only")]
THEMES = [("classic", "Classic"), ("cyber", "Cyber"), ("frozen", "Frozen"), ("candy", "Candy"), ("gold", "Black & gold"), ("matrix", "Matrix"), ("shuffle", "Shuffle")]
LIGHTS = ["auto", "warm", "multi", "rainbow", "chase", "candy", "sparkle", "wipe", "burst", "breathe"]

DEFAULTS = {
    "playlist": [
        {"type": "scene", "scene": "tree", "seconds": 480, "enabled": True},
        {"type": "scene", "scene": "flakes", "seconds": 90, "enabled": True},
        {"type": "scene", "scene": "tree", "seconds": 480, "enabled": True},
        {"type": "scene", "scene": "fireworks", "seconds": 90, "enabled": True},
    ],
    "shuffle": False,
    "display": {"corners": None, "rotate": 0, "mirror": False, "aspect": "9:16", "brightness": 1.0, "edge_fade": 0.05, "quality": "auto"},
    "tree": {"spin": 0.12, "lights": "auto", "foliage": 1.0, "star": True, "presents": True, "photo_spotlight": True,
             "style": "auto", "shape": "classic", "color": "", "ornaments": 1.0, "light_amount": 1.0, "garland": True, "render": "prerender"},
    "snow": {"amount": 0.55, "wind": 0.3, "big_flakes": True},
    "extras": {"santa": True, "santa_every_min": 4, "shooting_stars": True, "magic_swirl": True},
    "greeting": {"show": True, "text": "Merry Christmas", "position": "bottom"},
    "newyear": {"countdown": True},
    "video": {"volume": 0.8},
    "fps": 60,
    "auto_update": True,
    "theme": "classic",
}

lock = threading.Lock()
HOTSPOT_FILE = os.path.join(RUN, "hotspot.json")
HOTSPOT_CON = "holodeck-setup"


def nmcli(*args, timeout=40):
    try:
        r = subprocess.run(["sudo", "-n", "/usr/bin/nmcli"] + list(args), capture_output=True, text=True, timeout=timeout)
        return r.returncode, r.stdout, r.stderr
    except (OSError, subprocess.TimeoutExpired) as e:
        return 1, "", str(e)


def has_lan_ip():
    try:
        out = subprocess.run(["ip", "-4", "-o", "addr", "show", "scope", "global"], capture_output=True, text=True, timeout=5).stdout
    except (OSError, subprocess.TimeoutExpired):
        return False
    for line in out.splitlines():
        if "10.42.0.1/" in line:  # our own setup hotspot
            continue
        return True
    return False


def hotspot_active():
    return os.path.exists(HOTSPOT_FILE)


def start_hotspot():
    pw = "holiday-" + secrets.token_hex(3)
    subprocess.run(["sudo", "-n", "/usr/sbin/rfkill", "unblock", "wifi"], capture_output=True, timeout=10)
    nmcli("radio", "wifi", "on")
    time.sleep(4)
    try:
        wifi_scan()
    except Exception:
        pass
    code, out, err = nmcli("dev", "wifi", "hotspot", "ifname", "wlan0", "con-name", HOTSPOT_CON, "ssid", "Holodeck-Setup", "password", pw)
    if code == 0:
        with open(HOTSPOT_FILE + ".tmp", "w") as f:
            json.dump({"ssid": "Holodeck-Setup", "password": pw}, f)
        os.replace(HOTSPOT_FILE + ".tmp", HOTSPOT_FILE)
        ctl("setup on")
        return True
    sys.stderr.write("hotspot failed: %s %s\n" % (out, err))
    return False


def stop_hotspot():
    nmcli("con", "down", HOTSPOT_CON)
    nmcli("con", "delete", HOTSPOT_CON)
    try:
        os.remove(HOTSPOT_FILE)
    except FileNotFoundError:
        pass


def net_watch():
    """No network a minute after boot: open a setup Wi-Fi so a phone can pick the home network."""
    time.sleep(20)
    no_net_since = None
    while True:
        try:
            if hotspot_active():
                no_net_since = None
            elif has_lan_ip():
                no_net_since = None
            else:
                no_net_since = no_net_since or time.time()
                if time.time() - no_net_since > 45 and os.path.exists("/sys/class/net/wlan0"):
                    start_hotspot()
        except Exception as e:  # keep watching whatever happens
            sys.stderr.write("net_watch: %s\n" % e)
        time.sleep(10)


def installed_version():
    try:
        with open(os.path.join(SHARE, "VERSION")) as f:
            return f.read().strip()
    except FileNotFoundError:
        return "dev"


def http_get(url, dest=None, limit=200 * 1024 * 1024):
    import urllib.request
    req = urllib.request.Request(url, headers={"User-Agent": "holodeck-updater", "Accept": "application/vnd.github+json"})
    with urllib.request.urlopen(req, timeout=60) as r:
        if dest is None:
            return r.read(2 * 1024 * 1024)
        got = 0
        with open(dest, "wb") as f:
            while True:
                chunk = r.read(1 << 20)
                if not chunk:
                    break
                got += len(chunk)
                if got > limit:
                    raise IOError("update too large")
                f.write(chunk)
        return got


def latest_release():
    import urllib.request, urllib.error
    req = urllib.request.Request("https://api.github.com/repos/%s/releases/latest" % REPO,
                                 headers={"User-Agent": "holodeck-updater", "Accept": "application/vnd.github+json"})
    if UPDATE_CACHE["etag"] and UPDATE_CACHE["release"]:
        req.add_header("If-None-Match", UPDATE_CACHE["etag"])
    try:
        with urllib.request.urlopen(req, timeout=20) as r:
            rel = json.loads(r.read(2 * 1024 * 1024))
            UPDATE_CACHE["etag"] = r.headers.get("ETag")
            UPDATE_CACHE["release"] = rel
            return rel
    except urllib.error.HTTPError as e:
        if e.code == 304 and UPDATE_CACHE["release"]:
            return UPDATE_CACHE["release"]
        raise


def check_update(install=True):
    """Pull the newest release of the Holodeck repo and install it if it is newer."""
    import hashlib
    UPDATE_STATE.update(checked=time.time(), error=None, state="checking")
    try:
        rel = latest_release()
        tag = rel.get("tag_name", "")
        UPDATE_STATE["latest"] = tag
        cur = installed_version()
        if not tag or tag == cur:
            UPDATE_STATE["state"] = "current"
            return
        assets = {a["name"]: a["browser_download_url"] for a in rel.get("assets", [])}
        if "holodeck-update.tar.gz" not in assets or "holodeck-update.tar.gz.sha256" not in assets:
            UPDATE_STATE["state"] = "current"
            return
        if not install:
            UPDATE_STATE["state"] = "available"
            return
        UPDATE_STATE["state"] = "downloading"
        os.makedirs(UPDATE_DIR, exist_ok=True)
        tarp = os.path.join(UPDATE_DIR, "holodeck-update.tar.gz")
        http_get(assets["holodeck-update.tar.gz"], tarp)
        want = http_get(assets["holodeck-update.tar.gz.sha256"]).decode().split()[0].strip().lower()
        h = hashlib.sha256()
        with open(tarp, "rb") as f:
            for chunk in iter(lambda: f.read(1 << 20), b""):
                h.update(chunk)
        if h.hexdigest() != want:
            raise IOError("checksum mismatch")
        UPDATE_STATE["state"] = "installing"
        r = subprocess.run(["sudo", "-n", "/usr/lib/holodeck/apply-update", tarp, tag], capture_output=True, text=True, timeout=300)
        if r.returncode != 0:
            raise IOError((r.stderr or r.stdout).strip()[-200:] or "install failed")
        UPDATE_STATE["state"] = "installed"
    except Exception as e:
        if "404" in str(e):
            UPDATE_STATE.update(state="current", error=None)
            return
        UPDATE_STATE.update(state="error", error=str(e)[:200])


def update_loop():
    time.sleep(20)
    while True:
        cfg = load_config()
        if cfg.get("auto_update", True) and UPDATE_STATE["state"] not in ("downloading", "installing"):
            check_update(install=True)
        time.sleep(UPDATE_EVERY)


def wifi_scan():
    nmcli("dev", "wifi", "rescan", timeout=15)
    code, out, _ = nmcli("-t", "-f", "SSID,SIGNAL,SECURITY", "dev", "wifi", "list", timeout=20)
    nets = {}
    for line in out.splitlines():
        parts = re.split(r"(?<!\\):", line)
        if len(parts) < 3:
            continue
        ssid = parts[0].replace("\\:", ":")
        if not ssid or ssid == "Holodeck-Setup":
            continue
        sig = int(parts[1] or 0)
        if ssid not in nets or nets[ssid]["signal"] < sig:
            nets[ssid] = {"ssid": ssid, "signal": sig, "secure": parts[2] not in ("", "--")}
    found = sorted(nets.values(), key=lambda n: -n["signal"])
    cache = os.path.join(RUN, "wifi_scan.json")
    if found:
        try:
            with open(cache, "w") as f:
                json.dump(found, f)
        except OSError:
            pass
        return found
    try:
        with open(cache) as f:
            return json.load(f)
    except (OSError, ValueError):
        return []


def wifi_join(ssid, password):
    was_hotspot = hotspot_active()
    if was_hotspot:
        stop_hotspot()
        time.sleep(2)
    args = ["dev", "wifi", "connect", ssid, "ifname", "wlan0"]
    if password:
        args += ["password", password]
    code, out, err = nmcli(*args, timeout=60)
    if code != 0 and was_hotspot:
        start_hotspot()
    if code == 0:
        ctl("setup on")
    return code == 0, (err or out).strip()


def ensure_dirs():
    for d in (DATA, VIDEOS, PHOTOS):
        os.makedirs(d, exist_ok=True)


def token():
    try:
        with open(TOKEN_FILE) as f:
            t = f.read().strip()
            if len(t) >= 16:
                return t
    except FileNotFoundError:
        pass
    t = secrets.token_urlsafe(18)
    tmp = TOKEN_FILE + ".tmp"
    with open(tmp, "w") as f:
        f.write(t + "\n")
    os.chmod(tmp, 0o640)
    os.replace(tmp, TOKEN_FILE)
    return t


def merge(base, over):
    out = json.loads(json.dumps(base))
    for k, v in (over or {}).items():
        if isinstance(v, dict) and isinstance(out.get(k), dict):
            out[k] = merge(out[k], v)
        else:
            out[k] = v
    return out


def load_config():
    try:
        with open(CONFIG) as f:
            return merge(DEFAULTS, json.load(f))
    except (FileNotFoundError, json.JSONDecodeError):
        return json.loads(json.dumps(DEFAULTS))


def clean_config(c):
    c = merge(DEFAULTS, c if isinstance(c, dict) else {})
    pl = []
    for it in c.get("playlist", [])[:64]:
        if not isinstance(it, dict):
            continue
        if it.get("type") == "video":
            name = safe_name(str(it.get("file", "")))
            if not name:
                continue
            pl.append({"type": "video", "file": name, "plays": max(1, min(50, int(it.get("plays", 1) or 1))),
                       "fit": "fit" if it.get("fit") == "fit" else "fill", "snow": bool(it.get("snow", False)),
                       "enabled": bool(it.get("enabled", True))})
        else:
            sc = it.get("scene") if it.get("scene") in dict(SCENES) else "tree"
            pl.append({"type": "scene", "scene": sc, "seconds": max(10, min(24 * 3600, float(it.get("seconds", 300) or 300))),
                       "enabled": bool(it.get("enabled", True))})
    c["playlist"] = pl
    d = c["display"]
    cs = d.get("corners")
    if not (isinstance(cs, list) and len(cs) == 4 and all(isinstance(p, list) and len(p) == 2 for p in cs)):
        d["corners"] = None
    else:
        d["corners"] = [[max(-0.5, min(1.5, float(p[0]))), max(-0.5, min(1.5, float(p[1])))] for p in cs]
    d["rotate"] = int(d.get("rotate", 0)) // 90 % 4 * 90
    if d.get("quality") not in ("auto", "best", "fast"):
        d["quality"] = "auto"
    if d.get("aspect") not in ("9:16", "2:3", "3:4", "1:1", "4:3", "16:9"):
        d["aspect"] = "9:16"
    c["greeting"]["text"] = str(c["greeting"].get("text", ""))[:60]
    if c.get("theme") not in dict(THEMES):
        c["theme"] = "classic"
    if c["tree"].get("lights") not in LIGHTS:
        c["tree"]["lights"] = "auto"
    tr = c["tree"]
    if tr.get("style") not in dict(TREE_STYLES):
        tr["style"] = "auto"
    if tr.get("shape") not in ("slim", "classic", "full"):
        tr["shape"] = "classic"
    if not (isinstance(tr.get("color"), str) and re.fullmatch(r"#[0-9a-fA-F]{6}", tr["color"])):
        tr["color"] = ""
    for k in ("ornaments", "light_amount", "foliage"):
        try:
            tr[k] = max(0.0, min(1.0, float(tr.get(k, 1.0))))
        except (TypeError, ValueError):
            tr[k] = 1.0
    tr["garland"] = bool(tr.get("garland", True))
    if tr.get("render") not in ("prerender", "live"):
        tr["render"] = "prerender"
    return c


def save_config(c):
    c = clean_config(c)
    with lock:
        tmp = CONFIG + ".tmp"
        with open(tmp, "w") as f:
            json.dump(c, f, indent=1)
        os.replace(tmp, CONFIG)
    ctl("reload")
    return c


def ctl(msg):
    try:
        s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        s.sendto(msg.encode(), CTL)
        s.close()
    except OSError:
        pass


def safe_name(name):
    name = os.path.basename(name.replace("\\", "/")).strip()
    name = re.sub(r"[^A-Za-z0-9 ._()\-]", "_", name)[:100]
    if not name or name.startswith("."):
        return ""
    return name


def list_media(kind):
    d = VIDEOS if kind == "video" else PHOTOS
    exts = VIDEO_EXT if kind == "video" else PHOTO_EXT
    out = []
    for n in sorted(os.listdir(d)) if os.path.isdir(d) else []:
        p = os.path.join(d, n)
        if os.path.isfile(p) and os.path.splitext(n)[1].lower() in exts:
            out.append({"name": n, "size": os.path.getsize(p)})
    return out


def status():
    try:
        with open(os.path.join(RUN, "status.json")) as f:
            s = json.load(f)
        s["live"] = time.time() - s.get("time", 0) < 10
        return s
    except (FileNotFoundError, json.JSONDecodeError):
        return {"live": False}


CMD_RE = re.compile(r"^(next|prev|santa|setup on|setup off|grid on|grid off|preview_end|reload|profile on|profile off|play \d{1,3}|mount (0|90|180|270) [01]|corners( -?\d+(\.\d+)?){8})$")


class Handler(http.server.BaseHTTPRequestHandler):
    server_version = "Holodeck"
    protocol_version = "HTTP/1.1"

    def log_message(self, fmt, *args):
        sys.stderr.write("%s %s\n" % (self.address_string(), fmt % args))

    # ---- helpers ----
    def authed(self):
        c = self.headers.get("Cookie", "")
        for part in c.split(";"):
            k, _, v = part.strip().partition("=")
            if k == "holodeck" and secrets.compare_digest(v, token()):
                return True
        return False

    def send(self, code, body=b"", ctype="application/json", headers=None):
        if isinstance(body, (dict, list)):
            body = json.dumps(body).encode()
        elif isinstance(body, str):
            body = body.encode()
        self.send_response(code)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self.send_header("X-Content-Type-Options", "nosniff")
        self.send_header("Referrer-Policy", "no-referrer")
        for k, v in (headers or {}).items():
            self.send_header(k, v)
        self.end_headers()
        if self.command != "HEAD":
            self.wfile.write(body)

    def body_json(self, limit=256 * 1024):
        n = int(self.headers.get("Content-Length", "0") or 0)
        if n > limit:
            raise ValueError("too large")
        raw = self.rfile.read(n) if n else b"{}"
        return json.loads(raw or b"{}")

    def page(self, name):
        with open(os.path.join(SHARE, "web", name), "rb") as f:
            return f.read()

    # ---- routes ----
    def do_GET(self):
        u = urllib.parse.urlparse(self.path)
        q = urllib.parse.parse_qs(u.query)
        if "pair" in q:
            if secrets.compare_digest(q["pair"][0], token()):
                open(os.path.join(DATA, "setup_done"), "a").close()
                ctl("setup off")
                return self.send(HTTPStatus.SEE_OTHER, "", "text/plain", {
                    "Location": "/", "Set-Cookie": "holodeck=%s; Path=/; Max-Age=31536000; HttpOnly; SameSite=Lax" % token()})
            return self.send(HTTPStatus.FORBIDDEN, self.page("pair.html"), "text/html; charset=utf-8")
        if u.path in ("/", "/index.html"):
            if not self.authed():
                return self.send(200, self.page("pair.html"), "text/html; charset=utf-8")
            return self.send(200, self.page("index.html"), "text/html; charset=utf-8")
        if u.path == "/icon.svg":
            return self.send(200, self.page("icon.svg"), "image/svg+xml")
        if not self.authed():
            return self.send(HTTPStatus.UNAUTHORIZED, {"error": "not paired"})
        if u.path == "/api/state":
            return self.send(200, {"config": load_config(), "status": status(), "videos": list_media("video"),
                                   "photos": list_media("photo"), "scenes": SCENES, "lights": LIGHTS, "themes": THEMES, "tree_styles": TREE_STYLES, "max_photos": MAX_PHOTOS,
                                   "hotspot": hotspot_active(), "version": installed_version(), "update": UPDATE_STATE})
        m = re.match(r"^/media/photos/([^/]+)$", u.path)
        if m:
            name = safe_name(urllib.parse.unquote(m.group(1)))
            p = os.path.join(PHOTOS, name)
            if name and os.path.isfile(p):
                with open(p, "rb") as f:
                    return self.send(200, f.read(), "image/png" if name.lower().endswith(".png") else "image/jpeg")
        return self.send(404, {"error": "not found"})

    do_HEAD = do_GET

    def do_POST(self):
        u = urllib.parse.urlparse(self.path)
        if u.path == "/api/showqr":
            ctl("setup on")
            return self.send(200, {"ok": True})
        if not self.authed():
            return self.send(HTTPStatus.UNAUTHORIZED, {"error": "not paired"})
        try:
            body = self.body_json()
        except (ValueError, json.JSONDecodeError):
            return self.send(400, {"error": "bad request"})
        if u.path == "/api/config":
            return self.send(200, {"config": save_config(body)})
        if u.path == "/api/cmd":
            cmd = str(body.get("cmd", ""))
            if not CMD_RE.match(cmd):
                return self.send(400, {"error": "unknown command"})
            ctl(cmd)
            if cmd == "setup off":
                open(os.path.join(DATA, "setup_done"), "a").close()
            return self.send(200, {"ok": True})
        if u.path == "/api/wifi/scan":
            return self.send(200, {"networks": wifi_scan(), "hotspot": hotspot_active()})
        if u.path == "/api/wifi/join":
            ssid = str(body.get("ssid", ""))[:64]
            pw = str(body.get("password", ""))[:64]
            if not ssid:
                return self.send(400, {"error": "Pick a network."})
            if hotspot_active():
                # reply first: the phone loses this Wi-Fi the moment the Pi switches over
                self.send(200, {"ok": True, "pending": True})
                threading.Thread(target=wifi_join, args=(ssid, pw), daemon=True).start()
                return
            ok, msg = wifi_join(ssid, pw)
            return self.send(200 if ok else 400, {"ok": ok, "error": None if ok else "Could not join: " + msg[:160]})
        if u.path == "/api/update":
            if UPDATE_STATE["state"] in ("checking", "downloading", "installing"):
                return self.send(200, {"update": UPDATE_STATE})
            threading.Thread(target=check_update, daemon=True).start()
            return self.send(200, {"ok": True})
        if u.path == "/api/system":
            action = body.get("action")
            cmds = {"restart": ["sudo", "-n", "/usr/bin/systemctl", "restart", "holodeck.service"],
                    "reboot": ["sudo", "-n", "/usr/bin/systemctl", "reboot"],
                    "poweroff": ["sudo", "-n", "/usr/bin/systemctl", "poweroff"]}
            if action not in cmds:
                return self.send(400, {"error": "unknown action"})
            self.send(200, {"ok": True})
            threading.Timer(0.5, lambda: subprocess.run(cmds[action], check=False)).start()
            return
        return self.send(404, {"error": "not found"})

    def do_PUT(self):
        u = urllib.parse.urlparse(self.path)
        if not self.authed():
            return self.send(HTTPStatus.UNAUTHORIZED, {"error": "not paired"})
        if u.path != "/api/upload":
            return self.send(404, {"error": "not found"})
        q = urllib.parse.parse_qs(u.query)
        kind = q.get("kind", [""])[0]
        name = safe_name(q.get("name", [""])[0])
        ext = os.path.splitext(name)[1].lower()
        n = int(self.headers.get("Content-Length", "0") or 0)
        if kind == "video":
            if ext not in VIDEO_EXT or n <= 0 or n > MAX_VIDEO:
                return self.send(400, {"error": "Use an mp4, mov, mkv or webm file under 1 GB."})
            dest_dir = VIDEOS
        elif kind == "photo":
            if ext not in PHOTO_EXT or n <= 0 or n > MAX_PHOTO:
                return self.send(400, {"error": "Use a jpg or png photo."})
            if len(list_media("photo")) >= MAX_PHOTOS:
                return self.send(400, {"error": "The tree holds 16 photo ornaments. Remove one first."})
            dest_dir = PHOTOS
        else:
            return self.send(400, {"error": "bad kind"})
        free = shutil.disk_usage(dest_dir).free
        if n > free - 200 * 1024 * 1024:
            return self.send(400, {"error": "Not enough space on the card."})
        base, e = os.path.splitext(name)
        dest = os.path.join(dest_dir, name)
        i = 2
        while os.path.exists(dest):
            dest = os.path.join(dest_dir, "%s (%d)%s" % (base, i, e))
            i += 1
        tmp = os.path.join(dest_dir, ".upload-%s" % secrets.token_hex(6))
        left = n
        try:
            with open(tmp, "wb") as f:
                while left > 0:
                    chunk = self.rfile.read(min(1 << 20, left))
                    if not chunk:
                        raise IOError("connection closed")
                    f.write(chunk)
                    left -= len(chunk)
            os.replace(tmp, dest)
        except Exception:
            try:
                os.remove(tmp)
            except OSError:
                pass
            self.close_connection = True
            return self.send(500, {"error": "Upload did not finish."})
        saved = os.path.basename(dest)
        if kind == "video":
            c = load_config()
            c["playlist"].append({"type": "video", "file": saved, "plays": 1, "fit": "fill", "snow": False, "enabled": True})
            save_config(c)
        else:
            ctl("photos")
        return self.send(200, {"ok": True, "name": saved})

    def do_DELETE(self):
        u = urllib.parse.urlparse(self.path)
        if not self.authed():
            return self.send(HTTPStatus.UNAUTHORIZED, {"error": "not paired"})
        if u.path != "/api/media":
            return self.send(404, {"error": "not found"})
        q = urllib.parse.parse_qs(u.query)
        kind = q.get("kind", [""])[0]
        name = safe_name(q.get("name", [""])[0])
        d = VIDEOS if kind == "video" else PHOTOS if kind == "photo" else None
        if not d or not name or not os.path.isfile(os.path.join(d, name)):
            return self.send(404, {"error": "not found"})
        os.remove(os.path.join(d, name))
        if kind == "video":
            c = load_config()
            c["playlist"] = [it for it in c["playlist"] if not (it.get("type") == "video" and it.get("file") == name)]
            save_config(c)
        else:
            ctl("photos")
        return self.send(200, {"ok": True})


class Server(http.server.ThreadingHTTPServer):
    daemon_threads = True
    allow_reuse_address = True


def main():
    ensure_dirs()
    token()
    if not os.path.exists(CONFIG):
        save_config(DEFAULTS)
    threading.Thread(target=net_watch, daemon=True).start()
    threading.Thread(target=update_loop, daemon=True).start()
    srv = Server(("", PORT), Handler)
    print("holodeck web on port %d" % PORT, flush=True)
    srv.serve_forever()


if __name__ == "__main__":
    main()
