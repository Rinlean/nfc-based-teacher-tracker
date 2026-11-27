# Teacher Tracker

Teacher Tracker is an NFC-based faculty directory. An ESP32 sends card taps to a Python server over Wi-Fi. Students can search by name, filter by room, and sort by latest check-in. The directory shows the last received check-in room and Manila time. The faculty member’s current location may have changed.

## Start the web app

Run from the project root.

```powershell
python server.py
```

Open [the faculty directory](http://127.0.0.1:8000/). The server uses Python’s standard library and creates a local, Git-ignored `tracker.db` on first startup.

## Connect one ESP32 reader

Follow the [ESP32 wiring and setup guide](docs/ESP32-NFC-Setup.md). Connect the server PC and the ESP32 to the same 2.4 GHz network. Copy [the reader configuration template](src/reader_config.example.h) to `src/reader_config.h` and fill in the Wi-Fi settings. Run `ipconfig` to find the PC’s IPv4 address and set the firmware URL to `http://<PC-IPv4>:8000/api/scan`.

```powershell
pio device list
pio run -e si512_tracker -t upload --upload-port COM4
pio device monitor -p COM4 -b 115200
```

Replace `COM4` with the board’s actual port. The default reader ID is `CC101`. The tested board reports `Reader VersionReg: 0x82` at startup and `HTTP 200` after a successful tap.

## Add more readers

Give each ESP32 a unique reader ID. Use the same server URL and reader key on all boards. The [multiple-reader setup](docs/ESP32-NFC-Setup.md#add-more-reader-nodes) explains how to flash each board, name its room, and verify that a tag updates the directory across rooms.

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
