"""Compile production C with host-only device stubs; never accesses the board."""
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
VCVARS = Path(r"C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat")

def strip_comments(text):
    return re.sub(r"/\*.*?\*/", "", text, flags=re.S)

def auto_stubs(work):
    # Generate inert peripheral/menu functions only. All behavior exercised
    # by the state-machine scenarios has explicit stateful fakes in the test.
    game = strip_comments((ROOT / "Service/Src/game.c").read_text(encoding="utf-8-sig"))
    test = strip_comments((ROOT / "Tests/test_game.c").read_text(encoding="utf-8-sig"))
    implemented = set(re.findall(r"^\w+[ \t]+(\w+)\([^;{}]*\)\s*\{", test, re.M))
    definitions = []
    for header in sorted((ROOT / "Service/Inc").glob("*.h")) + sorted((ROOT / "BSP/Inc").glob("*.h")):
        if header.name in ("game.h", "score.h", "gd32f407_hal.h"):
            continue
        text = strip_comments(header.read_text(encoding="utf-8-sig"))
        for ret, name, args in re.findall(r"^(\w+(?:\s*\*)?)\s+(\w+)\(([^;{}]*?)\);", text, re.M):
            if name in implemented or not re.search(r"\b" + name + r"\s*\(", game):
                continue
            body = "" if ret == "void" else "return (" + ret + ")0;"
            definitions.append(f"{ret} {name}({args}) {{ {body} }}")
    (work / "auto_stubs.inc").write_text("\n".join(definitions), encoding="utf-8")

def run(name, sources, generated=False):
    with tempfile.TemporaryDirectory(prefix="boom-tests-") as directory:
        work = Path(directory)
        if generated:
            auto_stubs(work)
        includes = [work, ROOT / "Tests", ROOT / "Service/Inc", ROOT / "BSP/Inc", ROOT / "Tests/stubs"]
        args = " ".join('/I"' + str(p) + '"' for p in includes)
        files = " ".join('"' + str(ROOT / p) + '"' for p in sources)
        command = (f'call "{VCVARS}" >nul && cl /nologo /TC /utf-8 /W3 /wd4100 '
                   f'/DMACHINE_LOCK_FEATURE_ENABLE=0 /FI"{ROOT / "Tests/host_hal.h"}" '
                   f'{args} {files} /Fe:"{work / (name + ".exe")}"')
        result = subprocess.run(command, shell=True, cwd=work, capture_output=True)
        if result.returncode:
            raise RuntimeError((result.stdout + result.stderr).decode(errors="replace"))
        subprocess.run([str(work / (name + ".exe"))], check=True, cwd=work)

if __name__ == "__main__":
    run("game", ["Tests/test_game.c", "Service/Src/score.c"], True)
    run("drivers", ["Tests/test_drivers.c", "Service/Src/score.c"])
    run("account", ["Tests/test_account.c"])
    run("boom_award", ["Tests/test_boom_award.c", "Service/Src/score.c"])
    run("screen_game", ["Tests/test_screen_game.c", "Service/Src/score.c"], True)
