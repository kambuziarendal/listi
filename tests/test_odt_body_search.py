# SPDX-License-Identifier: MIT
"""Check extraction against real ZIPs generated independently of the reader."""
import os
from pathlib import Path
import shlex
import subprocess
import tempfile
import unittest
import zipfile

ROOT = Path(__file__).resolve().parents[1]
XML = """<o:document-content xmlns:o="urn:oasis:names:tc:opendocument:xmlns:office:1.0"
 xmlns:t="urn:oasis:names:tc:opendocument:xmlns:text:1.0">
 <o:body><o:text><t:p t:style-name="attributeToken">Silver<t:span>Finch</t:span>
 &amp; Bay<t:s t:c="2"/>Leaf</t:p><t:h>Heading</t:h>
 <o:annotation><t:p>commentToken</t:p></o:annotation>
 <t:tracked-changes><t:p>deletedToken</t:p></t:tracked-changes></o:text></o:body>
</o:document-content>"""


class OdtBodySearch(unittest.TestCase):
    def test_content_not_container(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            probe = root / "probe"
            subprocess.run([*shlex.split(os.environ.get("CXX", "c++")), "-std=c++17",
                            *shlex.split(os.environ.get("CPPFLAGS", "")), "-I", ROOT / "src",
                            ROOT / "src/OdtBodySearch.cpp", ROOT / "tests/odt-body-search.cpp",
                            "-ldl", "-o", probe], check=True)
            doc = root / "nameToken.odt"

            def write(xml):
                with zipfile.ZipFile(doc, "w") as z:
                    z.writestr("mimetype", "application/vnd.oasis.opendocument.text")
                    z.writestr("meta.xml", "<title>metaToken</title>")
                    z.writestr("content.xml", xml, compress_type=zipfile.ZIP_DEFLATED)

            def check(needle, expected):
                subprocess.run([probe, doc, needle, expected], check=True)

            write(XML)
            self.assertNotIn(b"SilverFinch", doc.read_bytes())
            check("SilverFinch & Bay  Leaf", "match")
            check("Heading", "match")
            for needle in ("metaToken", "nameToken", "attributeToken", "commentToken",
                           "deletedToken", "LeafHeading", "content.xml"):
                check(needle, "miss")
            write(XML[:-10])
            check("SilverFinch", "unreadable")
