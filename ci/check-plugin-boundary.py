"""Deterministic source and packaging checks; no builds or installed state."""
from pathlib import Path
import re
import sys

INCLUDE = re.compile(r'^\s*#\s*include\s*[<"]([^>"]+)[>"]', re.M)
PACKAGES = {
    "archive_extra": ("ArchiveExtraPlugin", "LISTI_PLUGIN_SYMBOL", "archiveWriter"),
    "inspect": ("InspectPlugin", "LISTI_PLUGIN_SYMBOL", "documentReader"),
    "media": ("MediaPlugin", "LISTI_MEDIA_PLUGIN_SYMBOL", "queueStep"),
    "net": ("NetPlugin", "LISTI_NET_PLUGIN_SYMBOL", "smbBrowse"),
    "tools": ("ToolsPlugin", "LISTI_TOOLS_PLUGIN_SYMBOL", "terminalSymbol"),
}


def plugin_includes(text, foreign):
    return [name for name in INCLUDE.findall(text)
            if "plugins/" in name.replace(chr(92), "/") or Path(name).name in foreign]


def violations(root):
    core = [p for p in (root / "src").rglob("*") if "vendor" not in p.parts and p.is_file()]
    own = {p.name for p in core}
    foreign = {p.name for p in (root / "plugins").rglob("*.h")} - own
    found = []
    for path in core:
        if path.suffix in (".c", ".cc", ".cpp", ".h", ".hpp"):
            for name in plugin_includes(path.read_text(errors="replace"), foreign):
                found.append(f"{path.relative_to(root)} includes plugin header {name}")
        elif path.name == "Makefile":
            for line in path.read_text().splitlines():
                if "plugins/" not in line:
                    continue
                if (path == root / "src/Makefile"
                        and line == "HISTORY_HELPER_SOURCE := ../plugins/tools"):
                    continue  # Explicit optional executable target, never a core source.
                found.append(f"{path.relative_to(root)} refers to plugins/")
    return found


def packaging_violations(root):
    def read(path):
        return (root / path).read_text()

    errors = []

    def require(ok, label):
        if not ok:
            errors.append(label)

    core = read("PackageInfo")
    abi = read("include/listi/PluginApi.h")
    loader = read("src/PluginLoader.cpp")
    package = read("packaging/package.sh")
    build = re.search(r'^version (\S+)$', core, re.M)
    api = re.search(r'^#define LISTI_PLUGIN_API_VERSION (\d+)u?$', abi, re.M)
    if not build or not api:
        return ["Core build version or public API version is missing"]
    build, api = build[1], api[1]
    forward = read("src/PluginApi.h")
    require(INCLUDE.findall(forward) == ["../include/listi/PluginApi.h"] and "struct " not in forward,
            "src/PluginApi.h must only forward to the public ABI")
    require(f" listi_build = {build}" in core and f" listi_plugin_api = {api}" in core,
            "Core provides must match the build and API versions")
    require("lib:libsmbclient" not in core and all(x in core for x in ("lib:libcurl", "lib:libssh2")),
            "SMB must remain optional; core network dependencies must remain available")
    staged = re.search(r'^for name in (.+); do$', package, re.M)
    require(staged and staged[1].split() == list(PACKAGES), "Packaging must stage all five add-ons")
    require('OUT="$PWD/$extra/add-ons/Listi"' in package, "Add-ons must stage at the loader path")
    require("ListiHistory" not in package.split("# Optional add-ons", 1)[0] and
            '"$extra/lib/listi/ListiHistory"' in package, "Deskbar helper must stage only in tools")
    for name, (accessor, symbol, capability) in PACKAGES.items():
        folder = root / "plugins" / name
        files = [folder / "PackageInfo", folder / "Makefile"]
        if not all(p.is_file() for p in files):
            errors.append(f"Missing metadata or build target for {name}")
            continue
        info, make = (f.read_text() for f in files)
        make = make.replace(chr(92) + chr(10), " ")
        require(f"name listi_{name}\nversion {build}\n" in info and
                f" listi_plugin_api == {api}" in info and f" listi_build == {build}" in info,
                f"{name}: package identity, build pin or API requirement mismatch")
        require("ABI := ../../include/listi/PluginApi.h" in make and
                re.search(r'^\$\(PLUGIN\):.*\$\(ABI\)', make, re.M),
                f"{name}: separate binary target must track the public ABI")
        require(f"PLUGIN := $(OUT)/listi_{name}" in make and "all: $(PLUGIN)" in make,
                f"{name}: missing separate add-on target")
        sources = re.search(r'^SOURCES := (.+)$', make, re.M)
        require(sources and all((folder / s.replace("$(CORE)", "../../src")).is_file()
                               for s in sources[1].split()),
                f"{name}: empty or missing add-on source list")
        definition = re.search(rf'\b{accessor}\([^)]*\)\s*\{{(.*?)(?=\n\}})', loader, re.S)
        expected_slot = f'slot{{"listi_{name}"' + ("" if symbol == "LISTI_PLUGIN_SYMBOL" else f", {symbol}")
        require(definition and expected_slot in definition[1] and capability in definition[1],
                f"{name}: loader identity, exported symbol or completeness guard missing")
    archive = read("plugins/archive_extra/PackageInfo")
    guards = read("plugins/archive_extra/Plugin.cpp")
    helper_requirements = re.compile(r"^\s*(?:cmd:arj|cmd:lha|lib:libarchive|arj|lha|libarchive)(?:\s|$)", re.M)
    require("LHA writing is available only with lha and libarchive" in archive and
            "ARJ (Store)" in archive and "LhaCanCreate() ? both : 0" in guards and
            "ArjCanCompress() ? both : uint32_t(kListiCanCreate)" in guards and
            not helper_requirements.search(archive) and
            not re.search(r"^\s*(?:cmd:)?(?:arj|lha)(?:\s|$)", core, re.M),
            "Archive helpers must remain optional and capability-gated")
    require("lib:libsmbclient" in read("plugins/net/PackageInfo"), "Net must declare Samba")
    require("VTERM_OBJECTS" in read("plugins/tools/Makefile") and
            "vendor/libvterm/src/*.c" not in read("src/Makefile"), "Only tools may link libvterm")
    for expression in ("plugin->apiVersion != LISTI_PLUGIN_API_VERSION", "strcmp(plugin->id, name)",
                       "if (stat(path.c_str(), &st))", "!complete(*plugin)"):
        require(expression in loader, f"Loader rejection/absence guard missing: {expression}")
    for source, guard in {
        "ArchiveExtra.cpp": "ArchiveExtraPlugin(&reason)",
        "InspectorContent.cpp": "if (!plugin)",
        "SpokenWindow.cpp": "if (!MediaPlugin()) return;",
        "GitHubAccount.cpp": "if (!NetPlugin()) return;",
        "SubtitleDownloadWindow.cpp": "if (!NetPlugin()) return;",
        "TerminalPanel.cpp": "if (!ToolsPlugin()) return B_NOT_SUPPORTED;",
        "FileBoardWindow.cpp": "if (!ToolsPlugin()) return;",
    }.items():
        require(guard in read("src/" + source), f"Missing optional-feature guard in {source}")
    return errors


def self_test():
    sample = '\n'.join(['#include "Writer.h"', '#include "../plugins/x/Writer.h"',
                        '#include "PluginApi.h"'])
    assert plugin_includes(sample, {"Writer.h"}) == ["Writer.h", "../plugins/x/Writer.h"]


if __name__ == "__main__":
    self_test()
    root = Path(__file__).resolve().parents[1]
    errors = violations(root) + packaging_violations(root)
    if errors:
        sys.exit("\n".join(errors))
    print("Plugin boundary: five separate targets; public ABI, package pins and guards checked")
