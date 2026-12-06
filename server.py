
"""Teacher tracker server. Stdlib only. Run: python server.py  ->  http://<laptop-ip>:8000"""
import hmac, json, os, re, socket, sqlite3, threading, time, mimetypes
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

HERE = os.path.dirname(os.path.abspath(__file__))
DB = os.environ.get("TRACKER_DB", os.path.join(HERE, "tracker.db"))
PORT = int(os.environ.get("PORT", 8000))
DISCOVERY_PORT = int(os.environ.get("DISCOVERY_PORT", 8001))
DISCOVERY_PING = b"TEACHER_TRACKER_DISCOVER"
READER_KEY = os.environ.get("READER_KEY", "reader-demo-key")  # must match the ESP32 firmware
ADMIN_KEY = os.environ.get("ADMIN_KEY", "admin-demo-key")
UID = re.compile(r"[0-9A-F]{8,20}")      # 4/7/10-byte NFC UID as hex
RID = re.compile(r"[A-Za-z0-9_-]{1,32}")  # reader id
CATEGORIES = ("office", "class")


def run(sql, *args):
    c = sqlite3.connect(DB, timeout=5)  # connection per request: threads never share one
    c.row_factory = sqlite3.Row
    try:
        with c:
            return [dict(r) for r in c.execute(sql, args)]
    finally:
        c.close()


def init():
    run("""create table if not exists teachers(
        uid text primary key, name text not null, visible integer not null default 1)""")
    if not any(column["name"] == "visible" for column in run("pragma table_info(teachers)")):
        run("alter table teachers add column visible integer not null default 1")
    run("create table if not exists readers(id text primary key, location text not null, category text not null default 'class')")
    if not any(column["name"] == "category" for column in run("pragma table_info(readers)")):
        run("alter table readers add column category text not null default 'class'")
    # one row per tag = last sighting only. shortcut: no scan history, add a scans table if the thesis needs "usual places"
    run("create table if not exists sightings(uid text primary key, reader text not null, ts integer not null)")


class H(BaseHTTPRequestHandler):

    # ADDED: Serve CSS, images, and other static files
    def serve_static(self, path):
        allowed_dir = os.path.realpath(os.path.join(HERE, "web"))
        file_path = os.path.realpath(
            os.path.join(allowed_dir, path.lstrip("/"))
        )

        # Prevent access outside the web folder
        if not file_path.startswith(allowed_dir + os.sep):
            return self.reply(403, {"error": "forbidden"})

        if not os.path.isfile(file_path):
            return self.reply(404, {"error": "file not found"})

        content_type = mimetypes.guess_type(file_path)[0] or "application/octet-stream"

        with open(file_path, "rb") as f:
            self.reply(200, f.read(), content_type)

    def reply(self, code, obj, ctype="application/json"):
        body = obj if isinstance(obj, bytes) else json.dumps(obj, separators=(",", ":")).encode()
        self.send_response(code)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(body)

    def key_ok(self, header, key):
        return hmac.compare_digest(self.headers.get(header, "").encode(), key.encode())

    def do_GET(self):
        path = self.path.split("?")[0]

        if path == "/":
            with open(os.path.join(HERE, "web", "index.html"), "rb") as f:
                self.reply(200, f.read(), "text/html; charset=utf-8")

        elif path == "/api/teachers":  # public: names + places only, never tag ids
            rows = run("""select t.name, r.location, r.category, s.reader, s.ts from teachers t
                          left join sightings s on s.uid = t.uid
                          left join readers r on r.id = s.reader
                          where t.visible = 1 order by t.name collate nocase""")
            self.reply(200, {"now": int(time.time()), "teachers": rows})

        elif path == "/api/admin":
            if not self.key_ok("X-Admin-Key", ADMIN_KEY):
                return self.reply(401, {"error": "key"})
            self.reply(200, {
                "unassigned": run("""select s.uid, r.location, s.ts from sightings s
                                     join readers r on r.id = s.reader
                                     where s.uid not in (select uid from teachers) order by s.ts desc"""),
                "readers": run("select id, location, category from readers order by id"),
                "teachers": run("select uid, name, visible from teachers order by name collate nocase"),
            })

        # ADDED: Serve image and CSS files
        elif path.startswith("/assets/") or path == "/styles.css":
            self.serve_static(path)

        else:
            self.reply(404, {"error": "not found"})

    def do_POST(self):
        try:
            n = int(self.headers.get("Content-Length", 0))
            if not 0 < n <= 4096:
                return self.reply(400, {"error": "bad body"})
            d = json.loads(self.rfile.read(n))
            if not isinstance(d, dict):
                raise ValueError
        except ValueError:
            return self.reply(400, {"error": "bad json"})

        path = self.path.split("?")[0]

        if path == "/api/scan":  # called by the ESP32 reader nodes
            if not self.key_ok("X-Reader-Key", READER_KEY):
                return self.reply(401, {"error": "key"})
            uid, rid = str(d.get("uid", "")).upper(), str(d.get("reader", ""))
            if not UID.fullmatch(uid) or not RID.fullmatch(rid):
                return self.reply(400, {"error": "bad input"})
            run("insert into readers(id, location) values(?, ?) on conflict(id) do nothing", rid, rid)
            run("""insert into sightings(uid, reader, ts) values(?, ?, ?)
                   on conflict(uid) do update set reader = excluded.reader, ts = excluded.ts""",
                uid, rid, int(time.time()))
            t = run("select name from teachers where uid = ?", uid)
            loc = run("select location from readers where id = ?", rid)[0]["location"]
            self.reply(200, {"ok": True, "known": bool(t), "name": t[0]["name"] if t else None, "location": loc})

        elif path in ("/api/admin/teacher", "/api/admin/reader", "/api/admin/visibility"):
            if not self.key_ok("X-Admin-Key", ADMIN_KEY):
                return self.reply(401, {"error": "key"})
            if path.endswith("teacher"):  # empty name removes the teacher
                uid, name = str(d.get("uid", "")).upper(), str(d.get("name", "")).strip()[:60]
                if not UID.fullmatch(uid):
                    return self.reply(400, {"error": "bad uid"})
                if name:
                    run("insert into teachers(uid, name) values(?, ?) on conflict(uid) do update set name = excluded.name", uid, name)
                else:
                    run("delete from teachers where uid = ?", uid)
            elif path.endswith("visibility"):
                uid, visible = str(d.get("uid", "")).upper(), d.get("visible")
                if not UID.fullmatch(uid) or type(visible) is not bool:
                    return self.reply(400, {"error": "bad visibility request"})
                updated = run("update teachers set visible = ? where uid = ? returning uid", visible, uid)
                if not updated:
                    return self.reply(404, {"error": "teacher not found"})
            else:
                rid, loc = str(d.get("id", "")), str(d.get("location", "")).strip()[:40]
                if not RID.fullmatch(rid) or not loc:
                    return self.reply(400, {"error": "bad input"})
                if "category" in d:
                    cat = str(d.get("category", "")).strip().lower()
                    if cat not in CATEGORIES:
                        return self.reply(400, {"error": "bad input"})
                    run("update readers set location = ?, category = ? where id = ?", loc, cat, rid)
                else:
                    run("update readers set location = ? where id = ?", loc, rid)
            self.reply(200, {"ok": True})
        else:
            self.reply(404, {"error": "not found"})


def start_discovery():
    if DISCOVERY_PORT <= 0:
        return
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    try:
        sock.bind(("0.0.0.0", DISCOVERY_PORT))
    except OSError as exc:
        sock.close()
        print(f"WARNING: UDP auto-discovery unavailable on port {DISCOVERY_PORT}: {exc}")
        return
    reply = f"TEACHER_TRACKER:{PORT}".encode()

    def loop():
        while True:
            try:
                data, addr = sock.recvfrom(64)
                if data.strip() == DISCOVERY_PING:
                    sock.sendto(reply, addr)
            except OSError:
                break

    threading.Thread(target=loop, daemon=True).start()
    print(f"Auto-discovery listening on UDP port {DISCOVERY_PORT}")


if __name__ == "__main__":
    init()
    if READER_KEY == "reader-demo-key" or ADMIN_KEY == "admin-demo-key":
        print("WARNING: default demo keys in use. Set READER_KEY and ADMIN_KEY before anyone else is on the network.")
    start_discovery()
    print(f"Serving on port {PORT}")
    ThreadingHTTPServer(("0.0.0.0", PORT), H).serve_forever()
