"""The last version of Agrigate Farm. Until 2.0 that was a program of its own, for a Windows computer that is always
on; now the app is (docs/farm.md). An installed Agrigate Farm updates by itself, so its last version puts the app in
its place: that takes over its settings and removes it (native/shared/.../app/AgrigateFarm.kt).

    python tools/last_farm.py agrigate-clean-2.0.412-windows.exe 2.0.412 out     on Windows, with Velopack's vpk

makes out/AgrigateFarm-2.0.412-full.nupkg and its feed out/releases.win.json. Workflow farm releases them. Both can go
once nobody has Agrigate Farm any more.
"""
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ICON = Path(__file__).resolve().parent.parent / "native" / "composeApp" / "icons" / "icon.ico"
PROGRAM = r"""
using System;
using System.Diagnostics;
using System.IO;

static class Farm {
  static void Main(string[] given) {
    if (given.Length > 0 && given[0].StartsWith("--veloapp")) return;   // the updater's own calls
    string app = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), @"AgrigateClean\current");
    string setup = Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "setup.exe");
    Process.Start(new ProcessStartInfo(setup, "--silent") { UseShellExecute = false }).WaitForExit();
    Process.Start(new ProcessStartInfo(Path.Combine(app, "Agrigate Clean.exe"), "--hidden") { UseShellExecute = false, WorkingDirectory = app });
  }
}
"""


def pack(setup: Path, version: str, out: Path) -> None:
    vpk = shutil.which("vpk") or str(Path.home() / ".dotnet" / "tools" / "vpk.exe")
    compiler = Path(os.environ["WINDIR"]) / "Microsoft.NET" / "Framework64" / "v4.0.30319" / "csc.exe"   # every Windows has it
    with tempfile.TemporaryDirectory() as folder:
        source, program = Path(folder) / "Farm.cs", Path(folder) / "program"
        source.write_text(PROGRAM)
        program.mkdir()
        shutil.copy(setup, program / "setup.exe")
        subprocess.check_call([compiler, "/nologo", "/target:winexe", f"/win32icon:{ICON}", f"/out:{program / 'agrigate-farm.exe'}", source])
        subprocess.check_call([vpk, "pack", "--packId", "AgrigateFarm", "--packTitle", "Agrigate Farm", "--packVersion", version, "--packDir", program,
                               "--mainExe", "agrigate-farm.exe", "--runtime", "win-x64", "--delta", "None", "--skipVeloAppCheck", "--outputDir", out, "--yes"])


if __name__ == "__main__":
    pack(Path(sys.argv[1]), sys.argv[2], Path(sys.argv[3]))
