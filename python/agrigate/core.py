"""ctypes binding to the core (core/agrigate.h, used by agrigate.farm). The core and its drivers hold all
logic; Python only moves bytes.

The library is $AGRIGATE_CORE_LIB, or the one next to this file, which is built on first use and after
a change (needs a C++17 compiler). Or build it yourself:  python -m agrigate.build_core
"""
from __future__ import annotations

import ctypes
import os
import threading
from pathlib import Path

HERE = Path(__file__).resolve().parent


def library_path() -> Path:
    from .build_core import LIBNAME, build, sources
    env = os.environ.get("AGRIGATE_CORE_LIB")
    if env and Path(env).exists():
        return Path(env)
    p = HERE / LIBNAME
    # rebuild when the core or the build secrets changed (an installed program has only the library)
    if p.exists() and p.stat().st_mtime >= max((f.stat().st_mtime for f in sources()), default=0):
        return p
    try:   # first use: build it next to this package (needs g++ or clang++)
        return build()
    except Exception as e:
        raise FileNotFoundError(f"{LIBNAME} not found and building it failed ({e}); "
                                "build it with: python -m agrigate.build_core") from e


_lib = None
_loading = threading.Lock()


def lib():
    global _lib
    with _loading:   # threads may be the first together, and it is built only once
        if _lib is None:
            _lib = load()
    return _lib


def load():
    L = ctypes.CDLL(str(library_path()))
    farm, text, i32, i64 = ctypes.c_void_p, ctypes.c_char_p, ctypes.c_int32, ctypes.c_int64

    def declare(names: str, *args, gives=None):
        for name in names.split():
            getattr(L, name).argtypes, getattr(L, name).restype = args, gives

    # a text it gives is the caller's to free, so it comes as a pointer
    declare("agrigate_open", text, ctypes.POINTER(farm), gives=farm)
    declare("agrigate_stop agrigate_close agrigate_free", farm)
    declare("agrigate_call", farm, text, text, text, ctypes.POINTER(i32), gives=farm)
    declare("agrigate_next", farm, i32, i64, i32, gives=farm)
    declare("agrigate_answer", farm, i32, i64, i32, i32, text, i32)
    declare("agrigate_opened", farm, i32, i64)
    declare("agrigate_received", farm, i32, i64, text, i32)
    declare("agrigate_closed", farm, i32, i64, text)
    return L


def taken(pointer) -> str | None:
    """A text the core gave, given back to it once copied; None for NULL."""
    if not pointer:
        return None
    try:
        return ctypes.string_at(pointer).decode(errors="replace")
    finally:
        lib().agrigate_free(pointer)
