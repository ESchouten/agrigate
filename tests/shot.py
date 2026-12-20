"""TEMPORARY: pictures of the settings window as Windows draws it (Dutch), into the log."""
import base64, ctypes, ctypes.wintypes, io, json, sys, tempfile, types
from pathlib import Path
sys.path.insert(0, "python")
try:
    import bleak  # noqa
except ImportError:
    m = types.ModuleType("bleak"); m.BleakClient = m.BleakScanner = object; sys.modules["bleak"] = m
import farm_app
from PIL import ImageGrab

ctypes.windll.shcore.SetProcessDpiAwareness(1)
farm_app.t = lambda key, *values: farm_app.TEXTS[key][1].format(*values)
farm_app.CONFIG = Path(tempfile.mkdtemp()) / "farm_server.json"
farm_app.CONFIG.write_text(json.dumps({"token": "", "sources": [
    {"name": "Robot 1", "driver": "astronaut", "address": "10.4.1.101"},
    {"name": "Robot 2", "driver": "astronaut", "address": "10.4.1.102"},
    {"driver": "t4c", "address": "10.4.1.1", "password": "0123456789abcdef", "contracts": ["milk", "cow"]},
    {"name": "Selectiepoort", "driver": "vc3"},
    {"driver": "dairyplan"}]}))
w = farm_app.Settings()
import tkinter
back = tkinter.Toplevel(w.root, bg="white")   # a clean sheet behind the windows
back.overrideredirect(True)
back.geometry(f"{w.root.winfo_screenwidth()}x{w.root.winfo_screenheight()}+0+0")
back.lower(w.root)


def grab(window, name):
    import time
    window.attributes("-topmost", True)   # above the sheet
    window.update()
    time.sleep(0.5)
    window.update()
    rect = ctypes.wintypes.RECT()
    ctypes.windll.user32.GetParent.restype = ctypes.wintypes.HWND
    frame = ctypes.windll.user32.GetParent(ctypes.wintypes.HWND(window.winfo_id()))
    failed = ctypes.windll.dwmapi.DwmGetWindowAttribute(ctypes.wintypes.HWND(frame), 9, ctypes.byref(rect), ctypes.sizeof(rect))
    box = (rect.left - 16, rect.top - 16, rect.right + 16, rect.bottom + 16)
    if failed:
        x, y = window.winfo_rootx(), window.winfo_rooty()
        box = (x - 24, y - 56, x + window.winfo_width() + 24, y + window.winfo_height() + 24)
    data = io.BytesIO()
    ImageGrab.grab(box).save(data, "PNG")
    text = base64.b64encode(data.getvalue()).decode()
    print("PICTURE", name, failed, box)
    for i in range(0, len(text), 120):
        print("B64", text[i:i + 120])
    print("END", name, flush=True)


def source():
    if not w.dialog or not w.dialog.top.winfo_viewable():
        return w.root.after(50, source)
    w.root.after(1200, lambda: (grab(w.dialog.top, "bron.png"), w.dialog.top.destroy()))


w.root.update()
w.list.selection_set(2)
w.root.after(1500, lambda: grab(w.root, "instellingen.png"))
w.root.after(2500, source)
w.root.after(2600, lambda: w.edit(2))
w.root.after(8000, w.root.destroy)
w.root.mainloop()
