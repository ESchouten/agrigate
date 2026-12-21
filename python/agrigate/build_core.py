"""Build the core and every driver with their C APIs (core/*.h) into a library next to this package.

    python -m agrigate.build_core          # needs a C++17 compiler (g++/clang++)
"""
import os
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent.parent
LIBNAME = {"darwin": "libagrigate_core.dylib", "win32": "agrigate_core.dll"}.get(sys.platform, "libagrigate_core.so")


def folders() -> list:
    """The C APIs, the core, a manure robot's session and each driver."""
    return [ROOT / "core", ROOT / "core" / "src", ROOT / "core" / "session", *sorted((ROOT / "drivers").glob("*/src"))]


def sources() -> list:
    """Everything the library is built from (to rebuild when one of them changed)."""
    files = [f for d in folders() for f in list(d.glob("*.cpp")) + list(d.glob("*.h"))]
    return files + [p for p in [ROOT / "drivers" / "secrets.h"] if p.exists()]


def build(out: Path = HERE / LIBNAME) -> Path:
    cxx = "clang++" if sys.platform == "darwin" else "g++"
    includes = [arg for d in folders() for arg in ("-I", str(d))]
    part = out.with_name(f"{out.name}.{os.getpid()}")   # whole or not at all: another process may be loading or building it
    with tempfile.TemporaryDirectory() as objects, ThreadPoolExecutor(os.cpu_count()) as pool:
        def compiled(numbered) -> str:
            i, file = numbered   # two drivers may have a file of the same name
            subprocess.check_call([cxx, "-std=c++17", "-O2", "-fPIC", "-fvisibility=hidden", "-pthread", *includes, "-c", str(file), "-o", f"{objects}/{i}.o"])
            return f"{objects}/{i}.o"

        files = list(pool.map(compiled, enumerate(f for f in sources() if f.suffix == ".cpp")))
        shared = {"darwin": ["-dynamiclib"], "win32": ["-shared", "-static"]}.get(sys.platform, ["-shared"])   # MinGW: its runtime inside the DLL
        subprocess.check_call([cxx, *shared, "-pthread", *files, "-o", str(part)])
    os.replace(part, out)
    return out


if __name__ == "__main__":
    print(build())
