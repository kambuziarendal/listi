# SPDX-License-Identifier: MIT
"""Exercise actual core and inspect readers without changing system libraries."""
import os
from pathlib import Path
import shlex
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


@unittest.skipUnless(sys.platform.startswith("linux"), "Linux linker wrap")
class DynamicExpat(unittest.TestCase):
    def test_reader_without_expat(self):
        with tempfile.TemporaryDirectory() as temp:
            binary = Path(temp) / "readers"
            inspect = ROOT / "plugins/inspect"
            sources = ("DocxExcerpt", "PptxExcerpt", "XlsxExcerpt", "XlsxWorksheet")
            subprocess.run([*shlex.split(os.getenv("CXX", "c++")), "-std=c++17",
                            *shlex.split(os.getenv("CPPFLAGS", "")), "-I", ROOT / "src", "-I", inspect,
                            ROOT / "tests/plugin-build/expat.cpp", ROOT / "src/EpubIdentity.cpp",
                            *(inspect / (source + ".cpp") for source in sources),
                            "-Wl,--wrap=dlopen", "-ldl", "-o", binary], check=True)
            subprocess.run([binary, ROOT / "tests/ebook/harbour.epub"], check=True)
