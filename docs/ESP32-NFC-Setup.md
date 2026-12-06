# Set up the ESP32 and NFC reader (HW-147C or RFID-RC522)

Use **`si512_tracker`** to post taps to the Python server, or **`si512_tag_test`** to verify the reader over USB serial. Both the red **HW-147C V0.0.1** and the blue **RFID-RC522 v1.3.3** tested with Teacher Tracker returned the Si512-compatible version signature `0x82` and read MIFARE Classic 1K cards over SPI.

## Wire the reader

Unplug USB before changing wires or switches. Removing USB also prevents the SPI signal wires from feeding power into the reader during a mode change.

### Option A: HW-147C

1. On the reader's two-position switch, move **1 away from ON** and **2 toward ON**. This matches the printed **SPI 0 1** row.
2. Connect the six signals below. Use the printed labels on each board. In particular, D23 is next to D22 on this ESP32.

| HW-147C pin | ESP32 Dev Module pin |
|---|---|
| VCC | 3V3 |
| GND | GND |
| SCK | D18 (GPIO18) |
| MISO | D19 (GPIO19) |
| MOSI | D23 (GPIO23) |
| SS | D27 (GPIO27) |

Leave IRQ, RST, SDA and SCL disconnected for the HW-147C.

### Option B: RFID-RC522 v1.3.3

The RFID-RC522 is SPI-only (no DIP switches), labels its SPI chip-select pin **`SDA`**, and needs **`RST`** wired so the chip does not float in power-down. Power it strictly from **3V3** (never 5V / VIN).

| RFID-RC522 pin | ESP32 Dev Module pin | Notes |
|---|---|---|
| 3.3V | 3V3 | 3.3V only |
| GND | GND | |
| SCK | D18 (GPIO18) | |
| MISO | D19 (GPIO19) | |
| MOSI | D23 (GPIO23) | |
| SDA | D27 (GPIO27) | RC522's SPI `SS` pin |
| RST | D22 (GPIO22) | Driven LOW→HIGH at startup by [src/si512_reader.h](../src/si512_reader.h) |
| IRQ | *(unconnected)* | Not used |

Plug the ESP32 into the computer with a USB data cable after wiring.

## Upload with PlatformIO on Windows

Open the folder containing [platformio.ini](../platformio.ini) in VS Code. Press **Ctrl+Shift+P**, select **PlatformIO: New Terminal**, then run `pio device list`. On the tested PC the **Silicon Labs CP210x USB to UART Bridge** appeared as **COM4**. Use the port shown for your board in both commands below. If Device Manager lists a CP2102 with **Code 28**, install the [Silicon Labs CP210x Windows driver](https://www.silabs.com/software-and-tools/usb-to-uart-bridge-vcp-drivers).

```powershell
pio run -e si512_tag_test -t upload --upload-port COM4
pio device monitor -p COM4 -b 115200
```

Specify the environment explicitly when running the standalone tag test; `si512_tracker` is the default environment. Close an existing monitor with **Ctrl+C** before uploading. Once the monitor is open, press and release the ESP32 button labeled **EN** to repeat the startup check.

## Verify a card tap

Expect these startup lines:

```text
Reader VersionReg: 0x82
Initiator bit: 1, antenna enable bits: 3
Tap a 13.56 MHz Type A test tag
```

Hold a spare MIFARE Classic 1K card flat against the reader antenna. A successful read prints **`Tag UID:` followed by hexadecimal digits**. If using NFC Tools on a phone for comparison, remove the colons from its serial number. Lift the card clear of the antenna, then present it again. On the bench, the reader printed the same UID as the phone and also read a second tag without an ESP32 reset.

| Monitor output | Interpretation |
|---|---|
| `PN532 did not respond over SPI` | The PN532 diagnostic is flashed. Upload `si512_tag_test` using the command above. |
| `Reader VersionReg: 0x82` | The ESP32 can read the chip over SPI. A UID line verifies the radio and card read. |
| `Type A request: Timeout in communication.` | Expected with the card away or held in place after a successful read. The test halts each card after reading. For persistent timeouts on fresh taps, check the initiator and antenna bits, then test with a phone-verified Type A card. |

Both environments use the MFRC522 library over 500 kHz SPI. After initialization the [shared reader driver](../src/si512_reader.h) sets bit 4 of `ControlReg` (`0x10`) to select Si512 initiator mode.

## Send taps to the Python server

1. Put the Windows PC and ESP32 on the same 2.4 GHz demo network.
2. Copy [the reader config template](../src/reader_config.example.h) to the Git-ignored `src/reader_config.h`, then fill in `TRACKER_WIFI_SSID` and `TRACKER_WIFI_PASS`. `TRACKER_SERVER_URL` is used only as a fallback — on boot (and automatically after any failed POST), each reader broadcasts `TEACHER_TRACKER_DISCOVER` on UDP port `8001` (`DISCOVERY_PORT`) and learns the server's current IPv4 address and port automatically. Keep an existing configured copy if you already have one.

   ```powershell
   Copy-Item src/reader_config.example.h src/reader_config.h
   ```

3. Start `python server.py` in the project folder. Expect `Auto-discovery listening on UDP port 8001` and `Serving on port 8000`. Open `http://127.0.0.1:8000/` on the PC.
4. Upload and monitor the reader. Replace COM4 if Windows assigns another port.

   ```powershell
   pio run -e si512_tracker -t upload --upload-port COM4
   pio device monitor -p COM4 -b 115200
   ```

5. Confirm the monitor prints `Discovered server: http://<PC-IPv4>:8000/api/scan` and `Ready`. Tap a spare tag and expect `HTTP 200`. An unassigned tag appears in the directory's admin view. Assign it to a test teacher, then lift and re-tap the tag (after the 1-second repeat cooldown) to verify the last-seen timestamp updates under room `CC101`.

## Add more reader nodes

1. Wire each additional ESP32 (HW-147C or RFID-RC522) as above. Connect all ESP32s to the same 2.4 GHz network as the server and keep `READER_KEY` matched on every board. If using a phone hotspot, set **Limit of connected devices** to **Unlimited** (or at least 4+) — a limit of 2 causes the second ESP32 to fail with `WiFi disconnected (reason 5)` (`ASSOC_TOOMANY`).
2. Before building and uploading each board, set `TRACKER_READER_ID` (in `src/reader_config.h` or [src/reader_node.ino](../src/reader_node.ino)) to a unique value, such as `CC101` for the first reader and `CCIT_OFFICE` for the second. IDs can contain 1–32 letters, digits, underscores, or hyphens, and are also used as each board's Wi-Fi hostname. Changing the source affects the next upload; a board already flashed keeps its previous ID.
3. Use `pio device list` to find the board's COM port. Upload `si512_tracker` with the command above, using that port. Repeat for each board.
4. Tap a tag at each reader and confirm `HTTP 200` in its serial monitor. In the web app, unlock **Admin**, select **Refresh admin data**, then use **Reader locations** to save a room label and `office`/`class` category for each ID.
5. Tap the same assigned tag at the first reader and then at the second. Confirm the directory updates to the second room and its check-in time.
