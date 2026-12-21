"""agrigate: the machines and animals of a farm behind one API, whatever make they are.

    from agrigate import Farm        a farm's milking robots, herd, gates (farm.py)
    from agrigate import Robot       a manure robot over Bluetooth (api.py)
"""
from .farm import Farm, FarmError, drivers

__all__ = ["Farm", "FarmError", "drivers", "KEYS", "PinRejected", "Robot", "RobotBusy", "RobotError", "Status", "find_robots"]


def __getattr__(name: str):   # only a program that uses the robot needs Bluetooth
    if name == "find_robots":
        from .discover import discover
        return discover
    if name in __all__:
        from . import api
        return getattr(api, name)
    raise AttributeError(name)
