# Teacher Tracker

Teacher Tracker is an NFC-based faculty directory. An ESP32 sends card taps to a Python server over Wi-Fi. Students can search by name, filter by room, and sort by latest check-in. The directory shows the last received check-in room and Manila time. The faculty member’s current location may have changed.

## Start the web app

Run from the project root.

```powershell
python server.py
```

Open [the faculty directory](http://127.0.0.1:8000/). The server uses Python’s standard library and creates a local, Git-ignored `tracker.db` on first startup.

## Connect one ESP32 reader

Follow the [ESP32 wiring and setup guide](docs/ESP32-NFC-Setup.md) (covers both the **HW-147C** and **RFID-RC522 v1.3.3** modules). Connect the server PC and the ESP32 to the same 2.4 GHz network. Copy [the reader configuration template](src/reader_config.example.h) to `src/reader_config.h` and fill in the Wi-Fi settings. Readers automatically discover `server.py` on the local network over UDP port `8001` (`DISCOVERY_PORT`) — `TRACKER_SERVER_URL` is only needed as a fallback if UDP broadcast is blocked.

```powershell
pio device list
pio run -e si512_tracker -t upload --upload-port COM4
pio device monitor -p COM4 -b 115200
```

Replace `COM4` with the board’s actual port. The default reader ID is `CC101` (also advertised as the board’s Wi-Fi hostname). Both tested HW-147C and RFID-RC522 v1.3.3 boards report `Reader VersionReg: 0x82` at startup, print `Discovered server: http://<PC-IPv4>:8000/api/scan`, and return `HTTP 200` after a successful tap.

## Add more readers

Give each ESP32 a unique reader ID (for example `CC101` and `CCIT_OFFICE`). Use the same Wi-Fi network and reader key on all boards; if using a phone hotspot, make sure its connected-devices limit is set to **Unlimited** (or at least 4+). The [multiple-reader setup](docs/ESP32-NFC-Setup.md#add-more-reader-nodes) explains how to flash each board, name its room, and verify that a tag updates the directory across rooms.

## Assign a tag and rehearse the defense

1. Tap a spare tag. Open **Admin** and unlock it with `admin-demo-key` on the private demo network.
2. If Admin was already unlocked, select **Refresh admin data**. Find the UID under **Unassigned tags**, enter a faculty name, and select **Assign**.
3. Use **Reader locations** to save a room label. Return to **Directory**, lift the card clear of the antenna, and tap again to show the updated time. If a second reader is available, tap there to show the room change.
4. In Admin, use **Hide** to remove the entry from the public directory and **Show** to restore it. **Remove** releases the tag for reassignment after confirmation.

The default keys are for the private demo network. On a shared network, set `READER_KEY` and `ADMIN_KEY` before starting the server and match the firmware’s reader key to the server.

## Run the smoke test

```powershell
python tests/test_smoke.py
```

The test uses a temporary database and checks scans, tag assignment, visibility, and room labels.
