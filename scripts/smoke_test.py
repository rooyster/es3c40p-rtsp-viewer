import argparse, sys, time
import serial
import serial.tools.list_ports as list_ports

ESPRESSIF_VID = 0x303A
REQUIRED = {"BOARD_READY"}
REPORT = ("BAT_MV=", "Found 8MB PSRAM", "espdisplay:", "LCD_", "TOUCH_", "BOOT_KEY=", "NET_", "RTSP_", "VIEW_", "WAKE=")

ap = argparse.ArgumentParser(); ap.add_argument("--port", required=True)
ap.add_argument("--timeout", type=float, default=15)
ap.add_argument("--reconnect-timeout", type=float, default=10)
a = ap.parse_args()

_board_sn = next((p.serial_number for p in list_ports.comports() if p.device == a.port), None)

def find_port(prefer):
    ports = list(list_ports.comports())
    if any(p.device == prefer for p in ports):
        return prefer
    return next((p.device for p in ports if p.vid == ESPRESSIF_VID
                 and (_board_sn is None or p.serial_number == _board_sn)), prefer)

def open_retry(prefer, timeout):
    t0, err = time.time(), None
    while time.time() - t0 < timeout:
        port = find_port(prefer)
        try:
            return serial.Serial(port, 115200, timeout=0.5)
        except serial.SerialException as e:
            err = e; time.sleep(0.3)
    raise SystemExit(f"SMOKE FAIL: no ESP32-S3 port reachable ({prefer}): {err}")

s = open_retry(a.port, a.reconnect_timeout)
port = s.port
s.dtr = False; s.rts = True; time.sleep(0.1); s.rts = False

seen, t0 = set(), time.time()
try:
    while time.time() - t0 < a.timeout and not REQUIRED <= seen:
        try:
            line = s.readline().decode(errors="replace")
        except serial.SerialException:
            s.close(); s = open_retry(port, a.reconnect_timeout); continue
        for m in REQUIRED:
            if m in line: seen.add(m)
        if any(r in line for r in REPORT): print(line.strip())
        if "Guru Meditation" in line or "abort()" in line:
            print("SMOKE FAIL: crash in boot log:", line.strip()); sys.exit(1)
finally:
    s.close()

missing = REQUIRED - seen
if missing:
    print("SMOKE FAIL: missing markers", missing); sys.exit(1)
print("smoke OK")
