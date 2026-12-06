"""Smoke test with a temporary database. Run: python tests/test_smoke.py"""
import json, os, socket, subprocess, sys, tempfile, time, urllib.request, urllib.error
from pathlib import Path

PORT = 8765
BASE = f"http://127.0.0.1:{PORT}"
RK, AK = "rk", "ak"


def call(path, body=None, headers=None):
    req = urllib.request.Request(BASE + path, data=body and json.dumps(body).encode(), headers=headers or {})
    try:
        with urllib.request.urlopen(req, timeout=3) as r:
            return r.status, json.loads(r.read())
    except urllib.error.HTTPError as e:
        return e.code, None


scan = lambda uid, key=RK, reader="CC101": call("/api/scan", {"reader": reader, "uid": uid}, {"X-Reader-Key": key})
admin = lambda path, body=None: call(path, body, {"X-Admin-Key": AK})

env = dict(os.environ, PORT=str(PORT), DISCOVERY_PORT=str(PORT + 1), READER_KEY=RK, ADMIN_KEY=AK, TRACKER_DB=os.path.join(tempfile.mkdtemp(), "t.db"))
srv = subprocess.Popen([sys.executable, str(Path(__file__).resolve().parents[1] / "server.py")], env=env)
try:
    for _ in range(50):  # wait for the port
        try: urllib.request.urlopen(BASE + "/", timeout=1); break
        except Exception: time.sleep(0.1)

    assert scan("04AABBCC")[1]["known"] is False                       # unknown tag is recorded, not rejected
    assert scan("04AABBCC", key="wrong")[0] == 401                     # bad reader key
    assert scan("not-hex")[0] == 400                                   # bad uid
    assert call("/api/admin")[0] == 401                                # admin needs key
    assert admin("/api/admin")[1]["unassigned"][0]["uid"] == "04AABBCC"

    assert admin("/api/admin/teacher", {"uid": "04aabbcc", "name": "Prof. Santos"})[0] == 200
    assert scan("04AABBCC")[1]["name"] == "Prof. Santos"
    t = call("/api/teachers")[1]["teachers"][0]
    assert (t["name"], t["location"], t["category"], t["reader"]) == ("Prof. Santos", "CC101", "class", "CC101") and t["ts"]
    assert "uid" not in t                                              # public API never leaks tag ids

    assert admin("/api/admin/visibility", {"uid": "04AABBCC", "visible": False})[0] == 200
    assert scan("04AABBCC")[1]["known"]
    assert call("/api/teachers")[1]["teachers"] == []
    assert admin("/api/admin")[1]["teachers"][0]["visible"] == 0
    assert admin("/api/admin/visibility", {"uid": "04AABBCC", "visible": True})[0] == 200
    assert call("/api/teachers")[1]["teachers"][0]["name"] == "Prof. Santos"

    admin("/api/admin/reader", {"id": "CC101", "location": "Room CC101"})
    assert call("/api/teachers")[1]["teachers"][0]["location"] == "Room CC101"

    assert scan("04AABBCC", reader="CCIT_OFFICE")[1]["location"] == "CCIT_OFFICE"
    assert call("/api/teachers")[1]["teachers"][0]["location"] == "CCIT_OFFICE"
    readers = admin("/api/admin")[1]["readers"]
    assert len(readers) == 2 and all("category" in r for r in readers)

    assert admin("/api/admin/reader", {"id": "CCIT_OFFICE", "location": "CCIT Faculty Room", "category": "office"})[0] == 200
    t = call("/api/teachers")[1]["teachers"][0]
    assert (t["location"], t["category"], t["reader"]) == ("CCIT Faculty Room", "office", "CCIT_OFFICE")
    assert any(r["id"] == "CCIT_OFFICE" and r["category"] == "office" for r in admin("/api/admin")[1]["readers"])
    assert admin("/api/admin/reader", {"id": "CCIT_OFFICE", "location": "CCIT Faculty Room", "category": "out"})[0] == 400
    assert admin("/api/admin/reader", {"id": "CCIT_OFFICE", "location": "Faculty Office 1"})[0] == 200
    assert call("/api/teachers")[1]["teachers"][0]["category"] == "office"

    with urllib.request.urlopen(BASE + "/", timeout=3) as r:
        assert r.status == 200
        html = r.read().decode("utf-8")
        for needle in ('id="latest-tap-banner"', 'id="count-office"', 'id="count-class"', 'id="admin-readers"'):
            assert needle in html
        assert "count-out" not in html and 'data-status="out"' not in html
        assert "enable-alerts-btn" not in html and "notify-btn" not in html
    with urllib.request.urlopen(BASE + "/assets/teacherTracker.png", timeout=3) as r:
        assert r.status == 200

    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as udp:
        udp.settimeout(2)
        udp.sendto(b"TEACHER_TRACKER_DISCOVER", ("127.0.0.1", PORT + 1))
        assert udp.recvfrom(64)[0] == f"TEACHER_TRACKER:{PORT}".encode()

    admin("/api/admin/teacher", {"uid": "04AABBCC", "name": ""})       # empty name removes
    assert call("/api/teachers")[1]["teachers"] == []
    print("all good")
finally:
    srv.terminate()
