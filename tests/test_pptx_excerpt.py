# SPDX-License-Identifier: MIT
"""Read the named slide in presentation order without loading other slide content."""
from pathlib import Path
import os
import shlex
import subprocess
import sys
import tempfile
import unittest
import zipfile

ROOT = Path(__file__).resolve().parents[1]
P = 'http://schemas.openxmlformats.org/presentationml/2006/main'
A = 'http://schemas.openxmlformats.org/drawingml/2006/main'
R = 'http://schemas.openxmlformats.org/officeDocument/2006/relationships'
PKG = 'http://schemas.openxmlformats.org/package/2006'
TYPES = (f'<Types xmlns="{PKG}/content-types"><Override PartName="/ppt/presentation.xml" '
         'ContentType="application/vnd.openxmlformats-officedocument.presentationml.presentation.main+xml"/></Types>')
PRESENTATION = (f'<p:presentation xmlns:p="{P}" xmlns:r="{R}"><p:sldIdLst>'
                '<p:sldId id="259" r:id="First"/><p:sldId id="256" r:id="Second"/>'
                '</p:sldIdLst></p:presentation>')
LINKS = (f'<Relationships xmlns="{PKG}/relationships">'
         f'<Relationship Id="Second" Type="{R}/slide" Target="slides/slide1.xml"/>'
         f'<Relationship Id="First" Type="{R}/slide" Target="/ppt/slides/slide4.xml"/>'
         '</Relationships>')


def slide_xml(paragraphs):
    return (f'<p:sld xmlns:p="{P}" xmlns:a="{A}"><p:cSld><p:spTree><p:sp><p:txBody>'
            + paragraphs + '</p:txBody></p:sp></p:spTree></p:cSld></p:sld>')


def paragraph(text):
    return '<a:p><a:r><a:t>' + text + '</a:t></a:r></a:p>'


class PptxExcerpt(unittest.TestCase):
    def test_slides(self):
        with tempfile.TemporaryDirectory() as tmp:
            probe = Path(tmp, 'probe')
            dl_flags = [] if sys.platform.startswith('haiku') else ['-ldl']
            subprocess.run([*shlex.split(os.environ.get("CXX", "c++")), "-std=c++17",
                            *shlex.split(os.environ.get("CPPFLAGS", "")), "-I", ROOT / "src", "-I", ROOT / "plugins/inspect",
                            ROOT / "plugins/inspect/PptxExcerpt.cpp", ROOT / "tests/helpers/pptx-excerpt.cpp",
                            *dl_flags, "-o", probe], check=True)
            path = Path(tmp, 'test.pptx')

            def package(first, links=LINKS):
                with zipfile.ZipFile(path, 'w', zipfile.ZIP_DEFLATED) as z:
                    z.writestr('ppt/slides/slide1.xml', slide_xml(paragraph('Last')))
                    z.writestr('[Content_Types].xml', TYPES)
                    z.writestr('ppt/_rels/presentation.xml.rels', links)
                    z.writestr('ppt/presentation.xml', PRESENTATION)
                    z.writestr('ppt/slides/slide4.xml', slide_xml(first))
                    z.writestr('ppt/notesSlides/notesSlide4.xml', slide_xml(paragraph('Notes only')))

            def view(page):
                run = subprocess.run([probe, path, str(page)], capture_output=True, text=True)
                return run.returncode, run.stdout

            package('<a:p><a:r><a:t>Side </a:t></a:r><a:r><a:t>én</a:t></a:r>'
                    '<a:br/><a:fld><a:t>Title</a:t></a:fld></a:p>' + paragraph('Body &amp; text'))
            self.assertEqual(view(1), (0, '2\nSide én\nTitle\nBody & text'))
            self.assertEqual(view(2), (0, '2\nLast'))
            self.assertEqual(view(3), (2, ''))
            self.assertEqual(view(0), (2, ''))
            package('')
            self.assertEqual(view(1), (0, '2\n'))
            package(paragraph('a' * 65535 + 'é'))
            self.assertEqual(view(1), (3, '2\n' + 'a' * 65535))
            package('', LINKS.replace('Id="First"', 'TargetMode="External" Id="First"'))
            self.assertEqual(view(1), (2, ''))
            package('', LINKS.replace('/ppt/slides/slide4.xml', '/ppt/missing.xml'))
            self.assertEqual(view(1), (2, ''))
            path.write_bytes(b'Not a presentation')
            self.assertEqual(view(1), (2, ''))


if __name__ == '__main__':
    unittest.main()
