"""Plugins may use the core. The core must never depend on a plugin."""
from pathlib import Path
import re
import sys
import tempfile

INCLUDE = re.compile(r'^\s*#\s*include\s*[<"]([^>"]+)[>"]', re.M)


def violations(root):
    core = [p for p in (root / "src").rglob("*") if "vendor" not in p.parts and p.is_file()]
    own = {p.name for p in core}
    foreign = {p.name for p in (root / "plugins").rglob("*.h")} - own
    found = []
    for path in core:
        if path.suffix in (".cpp", ".h"):
            for name in INCLUDE.findall(path.read_text(errors="replace")):
                if "plugins/" in name or Path(name).name in foreign:
                    found.append(f"{path.relative_to(root)} includes plugin header {name}")
        elif path.name == "Makefile" and "plugins" in path.read_text():
            found.append(f"{path.relative_to(root)} refers to plugins/")
    return found


def self_test():
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        (root / "src").mkdir()
        (root / "plugins/x").mkdir(parents=True)
        (root / "plugins/x/Writer.h").write_text("")
        (root / "src/Core.cpp").write_text('#include "Writer.h"\n#include "../plugins/x/Writer.h"\n')
        assert len(violations(root)) == 2, "boundary check misses violations"


if __name__ == "__main__":
    self_test()
    found = violations(Path(__file__).resolve().parents[1])
    if found:
        sys.exit("\n".join(found))
    print("Plugin boundary: the core does not depend on plugins")
