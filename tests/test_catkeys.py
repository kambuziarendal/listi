"""Portable staleness check for locales/en.catkeys.

`make check-catkeys` on Haiku is authoritative. This catches the common case, a
new or reworded literal without a regenerated template, on any host.
"""
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
LITERAL = r'"(?:[^"\\\n]|\\.)*"'
# Macros whose first argument is a literal to be collected, including the local
# aliases in ToolbarEditor.h and WorkspaceActions.h.
CALL = re.compile(
    r"\b(?:B_TRANSLATE(?:_CONTEXT|_COMMENT|_ALL|_MARK|_MARK_ALL|_MARK_COMMENT|_MARK_CONTEXT)?"
    r"|TOOLBAR_TEXT|TOOLBAR_MARK|ACTION_TEXT)\s*\(\s*((?:%s\s*)+)" % LITERAL)


class CatkeysTest(unittest.TestCase):
    def test_every_literal_is_in_the_english_template(self):
        lines = (ROOT / "locales/en.catkeys").read_text(encoding="utf-8").splitlines()
        keys = {line.split("\t")[0] for line in lines[1:]}
        missing = []
        # AutomaticHistoryHelper is a separate program with its own signature.
        for path in sorted((ROOT / "src").glob("*")):
            if path.suffix not in (".cpp", ".h") or path.name.startswith("AutomaticHistory"):
                continue
            for call in CALL.finditer(path.read_text(encoding="utf-8")):
                text = "".join(part[1:-1] for part in re.findall(LITERAL, call[1]))
                if text and normalise(text) not in {normalise(k) for k in keys}:
                    missing.append(f"{path.name}: {text}")
        self.assertEqual([], missing, "Run `make catkeys` on Haiku")


def normalise(text):
    # collectcatkeys re-escapes quotes and apostrophes differently from source.
    return text.replace("\\'", "'").replace('\\"', '"')


if __name__ == "__main__":
    unittest.main()
