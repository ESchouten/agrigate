"""The simulated robot over stdin and stdout, for the app on the computer (Simulator.kt) and its tests.

    python3 drivers/discovery/tests/fake_robot_server.py [--mode home|menu|driving] [--schedule on|off] [--version HEX] [--lang nl|en] [--step-seconds N]

Both ways: u16 length + bytes, as the Bluetooth line would carry them. When stdin closes, one line of JSON
on stderr tells what happened (the keys pressed, mode, answer, images_sent, drive), for a test.
"""
import argparse
import json
import os
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from fake_robot import FakeRobot  # noqa: E402


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--mode", default="home")
    ap.add_argument("--schedule", default="on")
    ap.add_argument("--version", default=b"DIS0018T4".hex())
    ap.add_argument("--lang", default="nl")
    ap.add_argument("--step-seconds", type=float, default=0, help="while it drives: so long for each step of its route")
    a = ap.parse_args()
    out = sys.stdout.buffer

    def send(data):
        out.write(struct.pack("<H", len(data)) + data)
        out.flush()

    robot = FakeRobot(send, schedule=a.schedule == "on", mode=a.mode, version=bytes.fromhex(a.version), lang=a.lang, step_s=a.step_seconds, clock=time.time if a.step_seconds else None)
    inp = sys.stdin.buffer
    while True:
        hdr = inp.read(2)
        if len(hdr) < 2:
            break
        robot.write(inp.read(struct.unpack("<H", hdr)[0]))
    sys.stderr.write(json.dumps({"pressed": robot.pressed, "mode": robot.mode, "answer": robot.answer,
                                 "schedule": robot.schedule, "sel": robot.sel,
                                 "images_sent": robot.images_sent, "drive": robot.drive_events}) + "\n")


if __name__ == "__main__":
    main()
