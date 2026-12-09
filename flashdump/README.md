# Factory firmware backup

`factory_full_16MB.bin` is the complete 16 MB flash of the board as delivered, read with
`esptool read_flash 0 0x1000000` (~210 s). The file is git-ignored (size, possibly Wi-Fi data in NVS).

Content: Arduino core 3.2 (IDF v5.4.1, build 2025-03-28), partitions nvs/otadata/app0 3M/app1 3M/ffat/coredump.
Factory test program: read LCD ID + pixel read-back test, button/LED, speaker, microphone, SD, Wi-Fi STA/AP, LVGL v8 widgets demo.

## Restore
```powershell
python -m esptool --chip esp32s3 --port COMx -b 921600 write_flash 0 flashdump/factory_full_16MB.bin
```
