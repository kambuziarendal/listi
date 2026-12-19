"""A disappearing test must not silently turn into a smaller passing native suite."""
from pathlib import Path
import runpy

ROOT = Path(__file__).resolve().parents[1]
required = runpy.run_path(str(ROOT / "tests/run-native-audit.py"))["REQUIRED"]
# Independent native programs requiring special fixtures, other build recipes or
# a second volume. Some are run in the extended or portable tiers instead.
other = set("""
app-icon archive-backends archive-extraction archive-job-fixtures archive-module-retry audio-metadata-probe
confirmed-remote-delete
album-panel-state album-rows album-summary audio-frame-duration media-film media-index media-tabs media-tree spoken-cover
media-archive media-film-native media-format-matrix media-format-play media-format-window media-tabs-native mini-stack-native
cross-volume-move directory-scaling github-panel folder-compare-network native-preview network-disconnect network-interruptions network-metadata
installed-folder-handler open-with open-with-receiver parsing-fuzz staging-budget theme
""".split())
# Not zero-argument native tests: the Python drivers supply the actual
# documents, arguments and assertions. Inventory presence is not execution.
fixture_drivers = {
    "folder-playback-cancel": "folder-playback-cancel.py",
    "odt-body-search": "test_odt_body_search.py",  # unittest discovery builds the ZIP probe
    "j4-recovery-host": "j4-recovery-host.py",  # python3 driver /path/to/Linux-adapter
}
for case, driver in fixture_drivers.items():
    if not (ROOT / "tests" / driver).is_file():
        raise SystemExit(f"Missing fixture driver for {case}: tests/{driver}")
other.update(fixture_drivers)
sources = {p.stem for p in (ROOT / "tests").glob("*.cpp")}
expected = set(required)
if (len(required) < 80 or len(required) != len(expected) or expected & other
        or sources != expected | other):
    raise SystemExit(f"Invalid test inventory. Missing: {sorted((expected | other) - sources)}; "
                     f"unclassified: {sorted(sources - (expected | other))}; "
                     f"double-classified: {sorted(expected & other)}")
print(f"Source inventory: {len(required)} required, {len(other)} explicitly non-default")
