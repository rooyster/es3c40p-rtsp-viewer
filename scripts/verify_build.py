import pathlib, sys

build = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else "build")
APP_MAX = 4 * 1024 * 1024

def fail(msg):
    print("VERIFY FAIL:", msg); sys.exit(1)

app = build / "espdisplay.bin"
if not app.exists(): fail(f"{app} missing")
size = app.stat().st_size
print(f"app size: {size} / {APP_MAX} ({100*size//APP_MAX}%)")
if size > APP_MAX * 0.95: fail("app fills >95% of the partition")

cfg = build / "config" / "sdkconfig.h"
if not cfg.exists(): fail("sdkconfig.h missing")
text = cfg.read_text()
for needle in ("CONFIG_IDF_TARGET_ESP32S3 1", "CONFIG_SPIRAM 1", "CONFIG_SPIRAM_MODE_OCT 1",
               'CONFIG_ESPTOOLPY_FLASHSIZE "16MB"', "CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG 1"):
    if needle not in text: fail(f"{needle} not set")
print("verify OK")
