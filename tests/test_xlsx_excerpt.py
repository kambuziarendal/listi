# SPDX-License-Identifier: MIT
"""Workbook order, cell data and bounded read-only Inspector extraction."""
from pathlib import Path
import os
import shlex
import subprocess
import sys
import tempfile
import unittest
import zipfile

ROOT = Path(__file__).resolve().parents[1]
SHEET = 'http://schemas.openxmlformats.org/spreadsheetml/2006/main'
RELS = 'http://schemas.openxmlformats.org/officeDocument/2006/relationships'
PKG = 'http://schemas.openxmlformats.org/package/2006'
TYPES = (f'<Types xmlns="{PKG}/content-types"><Override PartName="/xl/workbook.xml" '
         'ContentType="application/vnd.openxmlformats-officedocument.spreadsheetml.sheet.main+xml"/></Types>')
BOOK = (f'<workbook xmlns="{SHEET}" xmlns:r="{RELS}"><sheets>'
        '<sheet name="South" sheetId="4" r:id="T"/><sheet name="East" sheetId="2" r:id="S"/>'
        '</sheets></workbook>')
LINKS = (f'<Relationships xmlns="{PKG}/relationships">'
         f'<Relationship Id="S" Type="{RELS}/worksheet" Target="/xl/worksheets/z.xml"/>'
         f'<Relationship Id="T" Type="{RELS}/worksheet" Target="worksheets/y.xml"/>'
         f'<Relationship Id="str" Type="{RELS}/sharedStrings" Target="strings/books.xml"/>'
         f'<Relationship Id="web" Type="{RELS}/externalLink" TargetMode="External" '
         'Target="https://example.invalid/data"/></Relationships>')
STRINGS = (f'<sst xmlns="{SHEET}"><si><t>Ignored</t></si><si><r><t>Brød</t></r>'
           '<r><t> &amp; ost</t></r><rPh><t>phonetic</t></rPh></si></sst>')


def worksheet(rows):
    return f'<worksheet xmlns="{SHEET}"><sheetData>{rows}</sheetData></worksheet>'


class XlsxExcerpt(unittest.TestCase):
    def test_workbook(self):
        with tempfile.TemporaryDirectory() as tmp:
            probe = Path(tmp, "probe")
            subprocess.run([*shlex.split(os.environ.get("CXX", "c++")), "-std=c++17",
                            *shlex.split(os.environ.get("CPPFLAGS", "")), "-I", ROOT / "src", "-I", ROOT / "plugins/inspect",
                            ROOT / "plugins/inspect/XlsxExcerpt.cpp", ROOT / "plugins/inspect/XlsxWorksheet.cpp",
                            ROOT / "tests/helpers/xlsx-excerpt.cpp", *([] if sys.platform.startswith("haiku") else ["-ldl"]), "-o", probe], check=True)
            path = Path(tmp, "test.xlsx")
            first = ('<row r="2"><c r="B2" t="s"><v>1</v></c><c r="D2"><v>32.5</v></c></row>'
                     '<row r="9"><c t="inlineStr"><is><r><t>Jan</t></r><r><t>uary</t></r></is></c>'
                     '<c r="C9"><f>900+3</f><v>77</v></c><c r="E9"><f>100*2</f></c></row>')

            def preview(rows, links=LINKS, types=TYPES):
                with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as z:
                    z.writestr("xl/worksheets/z.xml", worksheet('<row><c t="b"><v>1</v></c></row>'))
                    z.writestr("xl/strings/books.xml", STRINGS)
                    z.writestr("xl/_rels/workbook.xml.rels", links)
                    z.writestr("[Content_Types].xml", types)
                    z.writestr("xl/worksheets/y.xml", worksheet(rows))
                    z.writestr("xl/workbook.xml", BOOK)
                run = subprocess.run([probe, path], capture_output=True, text=True)
                return run.returncode, run.stdout

            self.assertEqual(preview(first), (0, 'Sheet: South\nB2: Brød & ost   D2: 32.5\n'
                                              'A9: January   C9: [cached] 77   E9: [formula: no stored value]'
                                              '\n\nSheet: East\nA1: TRUE'))
            self.assertEqual(preview(first.replace('>1</v>', '>5</v>')), (2, ''))
            self.assertEqual(preview(first, LINKS.replace('Id="T"', 'TargetMode="External" Id="T"')), (2, ''))
            self.assertEqual(preview(first, types=TYPES.replace('sheet.main', 'other.main')), (2, ''))
            rows = '<row><c><v>1</v></c></row>' * 9
            code, excerpt = preview(rows)
            self.assertEqual(code, 3)
            self.assertIn('A8: 1', excerpt)
            self.assertNotIn('A9:', excerpt)
            self.assertIn('Sheet: East', excerpt)


if __name__ == "__main__":
    unittest.main()
