"""Offline tests of the command line (python/agrigate/__main__.py), with a manure robot and a farm
service made up on this computer. Run: python3 tests/test_command_line.py"""
import contextlib, io, json, os, sys, time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path[:0] = [str(ROOT / p) for p in ("drivers", "drivers/discovery/tests", "tests")]
from farm_test import run
from fake_robot import FakeRobot
from test_discovery import ADDRESS, IMAGES, Air
from test_farm_server import Service
from agrigate import links
from agrigate.__main__ import main

os.environ["AGRIGATE_PASSWORD"] = "4321"
ROBOT = "discovery:" + ADDRESS


def agrigate(*command, typed=()):
    """What a command prints, and how it ends. typed: the lines a user types, slowly."""
    def lines():
        for line in typed:
            time.sleep(0.5)
            yield line + "\n"
    out, err, sys.argv, sys.stdin = io.StringIO(), io.StringIO(), ["agrigate", *command], lines()
    with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
        end = main()
    return end, out.getvalue(), err.getvalue()


def robot(**how):
    links.keep("discovery " + ADDRESS, memory=IMAGES)
    Air.robot, Air.tries, Air.refuse = FakeRobot(**how), 0, 0


def test_drivers():
    end, out, _ = agrigate("drivers")
    assert end == 0 and "discovery    Lely Discovery     bluetooth  machines" in out and "t4c" in out


def test_a_manure_robot():
    robot()
    end, out, _ = agrigate("show", ROBOT)
    assert end == 0 and "discovery: ok" in out and "idle" in out and "schedule on, next run 21:00:00, battery 13.5 V" in out and Air.tries == 1
    end, out, _ = agrigate("start", "B", ROBOT)
    assert end == 0 and "working" in out and Air.robot.mode == "driving" and Air.robot.sel == 1
    end, out, err = agrigate("start", "A", ROBOT)
    assert end == 1 and err.count("agrigate: ") == 1 and Air.robot.mode == "driving"   # busy
    assert "agrigate answer yes|no" in agrigate("stop", ROBOT)[1]
    assert "idle" in agrigate("answer", "no", ROBOT)[1]
    assert "schedule off" in agrigate("schedule", "off", ROBOT)[1] and not Air.robot.planning
    assert "C  1 2 3" in agrigate("routes", ROBOT)[1]


def test_its_panel():
    robot()
    end, out, _ = agrigate("panel", ROBOT, typed=("", "u", "nothing", "d", "q"))
    assert end == 0 and Air.robot.pressed == ["up", "down"] and "13500" in out


def test_a_farm_service():
    with Service(token="geheim") as s:
        end, out, _ = agrigate("show", s.url, "--token", "geheim")
        assert end == 0 and "Robot 1" in out and "DINA 1" in out
        end, out, _ = agrigate("show", s.url, "--token", "geheim", "--json")
        assert len(json.loads(out)["machines"]) == 3
        assert "no machine that can do that" in agrigate("start", "A", s.url, "--token", "geheim")[2]
        end, _, err = agrigate("show", s.url)
        assert end == 1 and "token" in err
    assert "no driver" in agrigate("show", "robot://1")[2]


if __name__ == "__main__":
    run(globals())
