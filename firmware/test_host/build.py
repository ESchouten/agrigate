"""The buttons' firmware for a computer: its own code, the core and the robot's driver with the simulated
hardware (device.h) under them, instead of the ESP32's Bluetooth."""
import concurrent.futures
import glob
import os
import re
import subprocess
import tempfile

import lvgl_host

HERE = os.path.dirname(os.path.abspath(__file__))
FW = os.path.dirname(HERE)
ROOT = os.path.dirname(FW)
DEVICE = ("Arduino", "ESPmDNS", "FS", "LittleFS", "M5Unified", "Preferences", "Update", "WiFi", "WiFiClientSecure", "esp_core_dump", "esp_flash", "esp_heap_caps", "esp_http_server",
          "esp_log", "esp_mac", "esp_pthread", "esp_wps", "mbedtls/pk", "mbedtls/sha256")   # what the firmware includes of the hardware


def core():
    """The core and the driver, as platformio.ini takes them in (each library.json)."""
    files = []
    for lib in ("core", "drivers/discovery"):
        with open(os.path.join(ROOT, lib, "library.json")) as f:
            left_out = re.findall(r"-<([\w.]+)>", f.read())
        files += [p for p in glob.glob(os.path.join(ROOT, lib, "src", "*.cpp")) if os.path.basename(p) not in left_out]
    return sorted(files)


def program(files, exe):
    """[files] with LVGL and the screens' fonts under them, as [exe]."""
    out = tempfile.mkdtemp()
    headers = os.path.join(out, "headers")   # each leads to device.h
    for name in DEVICE:
        path = os.path.join(headers, name + ".h")
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "w") as f:
            f.write('#include "device.h"\n')
    include = [flag for d in (headers, HERE, os.path.join(FW, "src"), os.path.join(ROOT, "core", "src"), os.path.join(ROOT, "drivers", "discovery", "src")) for flag in ("-I", d)]

    lvgl = lvgl_host.flags()   # also fetches it, once

    def compiled(path):
        obj = os.path.join(out, os.path.basename(path) + ".o")
        subprocess.check_call(["c++", "-std=c++17", "-O1", "-g", "-Wall", "-c", *include, *lvgl, path, "-o", obj])
        return obj

    with concurrent.futures.ThreadPoolExecutor(max_workers=os.cpu_count() or 4) as pool:
        objects = list(pool.map(compiled, files))
    subprocess.check_call(["c++", *objects, *lvgl_host.objects(), "-pthread", "-o", exe])
    return exe


def buttons(exe):
    """The whole of it, as a program for m5.py."""
    ours = [p for p in glob.glob(os.path.join(FW, "src", "*.cpp")) if not p.endswith("BtLink.cpp")]
    return program(ours + core() + [os.path.join(HERE, "device.cpp"), os.path.join(HERE, "httpd.cpp")], exe)
