"""Offline tests: the Astronaut driver on the core (core/agrigate.h), fed with datagrams as a
robot's proxy sends them (the format was read on two Astronaut A4s), and once through the Python API
with a robot made up on this computer. Run: python3 drivers/astronaut/tests/test_astronaut.py"""
import os, socket, struct, sys, time

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", ".."))
from farm_test import Bench, Farm, drivers, ms, run, until

T0 = 1_795_430_000_000   # ms
ADDRESS = "10.4.1.101"


def message(mid, data, sender=3, dest=1):
    return struct.pack("<IHHHH", 0xD156, mid, sender, dest, len(data)) + data


def cow(responder, number, name):
    return message(0x116, struct.pack("<II", responder, number) + name.encode("utf-16-le") + b"\0\0")


def start_milking():
    return message(0x002, bytes(38))   # the teat positions; the driver only needs to know the milking started


def visit_end(v=1):
    return message(0x402, bytes([v, 0, 0, 0]))


def registration(on):
    return struct.pack("<IH", 0xD157, 1 if on else 0) + b"agrigate".ljust(22, b"\0")


class Robot(Bench):
    """The driver on a robot's line that opened at T0."""

    def __init__(self):
        super().__init__({"driver": "astronaut", "address": ADDRESS})
        self.opened(T0)

    def hear(self, datagram, t):
        self.received(t, datagram)

    def box(self, t):
        """The robot as the API gives it at t."""
        return self.machines(t)[0]


def test_listed():
    assert {"id": "astronaut", "name": "Lely Astronaut", "reads": ["presence"], "over": "udp", "port": 6000, "address": "required", "login": "none", "machine": "milkingRobot", "setup": False, "bluetooth": None, "home": None, "farm": []} in drivers()


def test_where_it_is_reached():
    for address, host, port in ((ADDRESS, ADDRESS, 6000), ("127.0.0.1:7000", "127.0.0.1", 7000)):
        task, = Bench({"driver": "astronaut", "address": address}).tasks(T0)
        assert task == {"do": "open", "line": {"kind": "udp", "host": host, "port": port}}


def test_registers_and_renews_every_two_seconds():
    r = Robot()
    assert r.sent(T0) == [registration(True)]
    assert r.sent(T0 + 1500) == []
    assert r.sent(T0 + 2000) == [registration(True)]


def test_goodbye():
    r = Robot()
    r.tasks(T0)
    r.stop()
    said, close, end = r.tasks(T0 + 1)
    assert (bytes.fromhex(said["hex"]), close, end) == (registration(False), {"do": "close"}, {"do": "end"})


def test_the_robot_is_a_machine_before_it_says_anything():
    r = Robot()
    box, source = r.box(T0), r.source()
    assert (box["id"], box["name"], box["kind"], box["identifies"], box["online"], box["animal"]) == ("astronaut", "Lely Astronaut", "milkingRobot", True, False, None)
    assert (source["online"], source["error"], source["message"]) == (False, "unreachable", "no message from " + ADDRESS)


def test_a_cow_is_identified():
    r = Robot()
    r.hear(cow(1000015, 15, "DINA 1"), T0 + 10)
    box = r.box(T0 + 20)
    assert box["online"] and ms(box["updated"]) == T0 + 10 and r.source()["error"] is None
    animal = box["animal"]
    assert (animal["number"], animal["name"], animal["responder"], ms(animal["since"])) == ("15", "DINA 1", "1000015", T0 + 10)
    assert r.events() == [("identified", "astronaut", "15", T0 + 10)]


def test_names_beyond_ascii():
    r = Robot()
    r.hear(cow(1000117, 117, "HERMINA Ü 6  "), T0)
    assert r.box(T0)["animal"]["name"] == "HERMINA Ü 6"


def test_the_same_cow_again_within_five_seconds_is_one_identification():
    r = Robot()
    r.hear(cow(1000015, 15, "DINA 1"), T0)
    r.hear(cow(1000015, 15, "DINA 1"), T0 + 3000)
    assert kinds(r) == [("identified", "15")]
    r.hear(cow(1000015, 15, "DINA 1"), T0 + 600_000)   # a next visit
    r.hear(cow(1000041, 41, "JANNA 2"), T0 + 600_500)
    assert kinds(r)[1:] == [("identified", "15"), ("identified", "41")] and r.box(T0 + 600_600)["animal"]["number"] == "41"


def test_other_messages_only_say_the_robot_is_there():
    r = Robot()
    r.hear(message(0x13B, bytes([10, 12, 9, 11])), T0)                    # quarter milk speed
    r.hear(cow(0, 0, ""), T0 + 1)                                         # no cow
    r.hear(b"\x57\xd1\x00\x00" + b"\0" * 20, T0 + 2)                     # not a message
    r.hear(cow(1000015, 15, "DINA 1")[:20], T0 + 3)                     # cut off
    box = r.box(T0 + 5)
    assert box["online"] and ms(box["updated"]) == T0 + 3 and box["animal"] is None and r.events() == []
    assert not r.box(T0 + 3 + 10_000)["online"] and r.source()["error"] == "unreachable"   # silent for 10 s


def test_through_python_with_a_robot_on_this_computer():
    robot = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    robot.bind(("127.0.0.1", 0))
    robot.settimeout(5)
    farm = Farm([{"driver": "astronaut", "address": "127.0.0.1:%d" % robot.getsockname()[1], "name": "Robot 1"}])
    said, client = robot.recvfrom(100)
    assert said == registration(True)
    robot.sendto(cow(1000015, 15, "DINA 1"), client)
    event = until(lambda: farm.events(wait=5)["events"])[0]
    assert (event["animal"]["name"], event["machine"]["name"]) == ("DINA 1", "Robot 1")
    assert farm.machine("Robot 1")["animal"]["number"] == "15" and farm.sources()[0]["online"]
    farm.close()
    deadline = time.time() + 5
    while robot.recvfrom(100)[0] != registration(False):   # the goodbye
        assert time.time() < deadline
    robot.close()


def test_milking_and_visit_end():
    r = Robot()
    r.hear(cow(1000015, 15, "DINA 1"), T0 + 1000)
    r.hear(start_milking(), T0 + 40000)
    box = r.box(T0 + 41000)
    assert ms(box["visitSince"]) == T0 + 40000 and box["animal"]["number"] == "15"
    r.hear(start_milking(), T0 + 41000)          # the same milking (the cups again)
    r.hear(visit_end(1), T0 + 400000)
    r.hear(visit_end(0), T0 + 430000)            # the robot's second word for the same end: not an event
    box = r.box(T0 + 431000)
    assert box["visitSince"] is None and box["state"] == "unknown"
    assert r.events() == [("identified", "astronaut", "15", T0 + 1000), ("visitStarted", "astronaut", "15", T0 + 40000), ("visitEnded", "astronaut", "15", T0 + 400000)]


def test_a_cow_walking_past_does_not_take_the_box():
    """Robot 1 also identifies the cows walking through to robot 2 (a TCS passage): the cow milked
    is the one identified closest to the start of the milking."""
    r = Robot()
    r.hear(cow(1000015, 15, "DINA 1"), T0 + 1000)       # into the box
    r.hear(cow(1000041, 41, "JANNA 2"), T0 + 30000)     # walks past to robot 2
    r.hear(start_milking(), T0 + 9000)
    box = r.box(T0 + 31000)
    assert box["animal"]["number"] == "15"   # not the passer-by identified after the start
    r.hear(visit_end(1), T0 + 300000)
    # as on a real robot: the cow milked is identified at the very moment her milking starts, the one
    # walking past to the next robot some seconds before (or after) it
    r.hear(cow(1000041, 41, "JANNA 2"), T0 + 670000)    # walks past
    r.hear(start_milking(), T0 + 690000)
    r.hear(cow(1000077, 77, "RIKA 3"), T0 + 690000)     # in the box, identified with the start
    r.hear(cow(1000042, 42, "BOUKJE 4"), T0 + 720000)   # walks past during the milking
    r.hear(visit_end(1), T0 + 1000000)
    box = r.box(T0 + 1001000)
    assert [animal for kind, animal in kinds(r) if kind == "visitStarted"] == ["15", "77"]
    assert [animal for kind, animal in kinds(r) if kind == "visitEnded"] == ["15", "77"]   # the cow of that milking, not the passer-by identified since


def test_milking_without_an_identification():
    r = Robot()
    r.hear(start_milking(), T0 + 1000)
    r.hear(visit_end(1), T0 + 300000)
    assert kinds(r) == [("visitStarted", None), ("visitEnded", None)]


def kinds(r):
    return [(kind, animal) for kind, _, animal, _ in r.events()]


def test_the_cups_go_on_again_during_a_milking():
    r = Robot()
    r.hear(cow(1000015, 15, "DINA 1"), T0 + 1000)
    r.hear(start_milking(), T0 + 1000)
    r.hear(cow(1000041, 41, "JANNA 2"), T0 + 150000)    # walks past
    r.hear(start_milking(), T0 + 200000)                # a cup was kicked off: on again
    r.hear(visit_end(1), T0 + 500000)
    assert kinds(r) == [("identified", "15"), ("visitStarted", "15"), ("identified", "41"), ("visitEnded", "15")]


def test_a_visit_end_lost_on_the_way():
    r = Robot()
    r.hear(cow(1000015, 15, "DINA 1"), T0 + 1000)
    r.hear(start_milking(), T0 + 1000)
    r.hear(visit_end(0), T0 + 430000)                   # its 1 never arrived: the 0 ends the milking
    assert r.box(T0 + 431000)["visitSince"] is None
    assert kinds(r) == [("identified", "15"), ("visitStarted", "15"), ("visitEnded", "15")]
    r.hear(cow(1000077, 77, "RIKA 3"), T0 + 600000)
    r.hear(start_milking(), T0 + 600000)
    r.hear(visit_end(1), T0 + 900000)
    r.hear(cow(1000081, 81, "DINA 8"), T0 + 905000)     # the next cow is quick
    r.hear(start_milking(), T0 + 905000)
    r.hear(visit_end(0), T0 + 930000)                   # the 0 of RIKA's end: not the end of DINA's milking
    assert ms(r.box(T0 + 931000)["visitSince"]) == T0 + 905000
    # neither word arrives: the next cow's start, with her identification, starts a new visit
    r.hear(cow(1000042, 42, "BOUKJE 4"), T0 + 1500000)
    r.hear(start_milking(), T0 + 1500500)
    r.hear(visit_end(1), T0 + 1800000)
    assert kinds(r)[-3:] == [("identified", "42"), ("visitStarted", "42"), ("visitEnded", "42")]


def test_the_place_has_the_cow_in_the_box_with_her_own_time():
    r = Robot()
    r.hear(cow(1000015, 15, "DINA 1"), T0 + 1000)
    r.hear(start_milking(), T0 + 1000)
    r.hear(cow(1000041, 41, "JANNA 2"), T0 + 5000)      # walks past
    animal = r.box(T0 + 20000)["animal"]
    assert (animal["number"], ms(animal["since"])) == ("15", T0 + 1000)


def refusal_record(responder):
    return message(0x3F7, bytes(6) + struct.pack("<HI", 18, responder) + bytes(18))   # 32 bytes, as on the robots


def test_a_refused_cow_and_one_walking_through():
    r = Robot()
    r.hear(cow(1000081, 81, "DINA 8"), T0 + 1000)
    r.hear(refusal_record(1000081), T0 + 9000)        # too early: let out without milking
    r.hear(cow(1000041, 41, "JANNA 2"), T0 + 60000)   # walks through to the next robot: no record
    r.hear(message(0x3F7, bytes(6) + struct.pack("<HI", 9, 1000041) + bytes(18)), T0 + 61000)   # another table: not a refusal
    assert kinds(r) == [("identified", "81"), ("refused", "81"), ("identified", "41")]


if __name__ == "__main__":
    run(globals())
