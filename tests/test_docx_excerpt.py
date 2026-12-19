# SPDX-License-Identifier: MIT
"""Exercise the Inspector's DOCX reader with independent ZIP/XML inputs."""
from pathlib import Path
import os
import shlex
import subprocess
import sys
import tempfile
import unittest
import zipfile

ROOT = Path(__file__).resolve().parents[1]
TYPES = """<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">
 <Override PartName="/word/document.xml"
 ContentType="application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml"/>
 </Types>"""
WORD = "http://schemas.openxmlformats.org/wordprocessingml/2006/main"


class DocxExcerpt(unittest.TestCase):
    def test_body_only_and_limits(self):
        with tempfile.TemporaryDirectory() as tmp:
            probe = Path(tmp, "probe")
            subprocess.run([*shlex.split(os.environ.get("CXX", "c++")), "-std=c++17",
                            *shlex.split(os.environ.get("CPPFLAGS", "")), "-I", ROOT / "src", "-I", ROOT / "plugins/inspect",
                            ROOT / "plugins/inspect/DocxExcerpt.cpp", ROOT / "tests/helpers/docx-excerpt.cpp",
                            *([] if sys.platform.startswith("haiku") else ["-ldl"]), "-o", probe], check=True)
            path = Path(tmp, "sample.docx")

            def preview(body, types=TYPES):
                with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as z:
                    z.writestr("[Content_Types].xml", types)
                    z.writestr("word/document.xml", body)
                    z.writestr("word/comments.xml", "excluded comment")
                result = subprocess.run([probe, path], capture_output=True, text=True)
                return result.returncode, result.stdout

            def document(paragraphs):
                return f'<w:document xmlns:w="{WORD}"><w:body>{paragraphs}</w:body></w:document>'

            body = document("""<w:p><w:r><w:t>Over</w:t></w:r><w:hyperlink>
             <w:r><w:t>view</w:t><w:tab/><w:t>&amp; notes</w:t></w:r></w:hyperlink></w:p>
             <w:p><w:del><w:r><w:delText>deleted</w:delText></w:r></w:del>
             <w:r><w:instrText>field instruction</w:instrText><w:t>Renée</w:t></w:r></w:p>""")
            self.assertEqual(preview(body), (0, "Overview\t& notes\nRenée"))
            self.assertEqual(preview(body.replace("w:", "alt:").replace("xmlns:w=", "xmlns:alt=")),
                             (0, "Overview\t& notes\nRenée"))
            self.assertEqual(preview(body[:-10]), (2, ""))
            self.assertEqual(preview(body, TYPES.replace("document.main+xml", "other+xml")), (2, ""))
            text = "a" * 65535
            self.assertEqual(preview(document("<w:p><w:r><w:t>" + text +
                                              "é!</w:t></w:r></w:p>")), (3, text))


if __name__ == "__main__":
    unittest.main()
