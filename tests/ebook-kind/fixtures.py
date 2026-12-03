# SPDX-License-Identifier: MIT
"""Small, local EPUB packages. Vary one link in the container/manifest/spine chain."""
from zipfile import ZIP_DEFLATED, ZIP_STORED, ZipFile

TITLE = "Harbour log"
PACKAGE = "OPS/book.opf"
CONTAINER = """<container version="1.0" xmlns="urn:oasis:names:tc:opendocument:xmlns:container">
<rootfiles><rootfile full-path="OPS/book.opf" media-type="application/oebps-package+xml"/></rootfiles>
</container>"""
OPF = """<package xmlns="http://www.idpf.org/2007/opf" version="3.0" unique-identifier="uid">
<metadata xmlns:dc="http://purl.org/dc/elements/1.1/"><dc:title>{title}</dc:title>
<dc:identifier id="uid">urn:listi:book:{uid}</dc:identifier><dc:language>en</dc:language>
<meta property="dcterms:modified">2026-01-01T00:00:00Z</meta></metadata><manifest>
<item id="nav" href="nav.xhtml" media-type="application/xhtml+xml" properties="nav"/>
<item id="chapter" href="{href}" media-type="{media}"/></manifest><spine>{spine}</spine></package>"""
CHAPTER = """<html xmlns="http://www.w3.org/1999/xhtml"><head><title>{title}</title></head>
<body><p>The lamp by the harbour.</p></body></html>"""
NAV = """<html xmlns="http://www.w3.org/1999/xhtml" xmlns:epub="http://www.idpf.org/2007/ops">
<head><title>Contents</title></head><body><nav epub:type="toc"><ol>
<li><a href="text/first.xhtml">One</a></li></ol></nav></body></html>"""


def make_book(path, title=TITLE, *, media="application/xhtml+xml", href="text/first.xhtml",
              spine='<itemref idref="chapter"/>', include_chapter=True, chapter=CHAPTER):
    with ZipFile(path, "w", compression=ZIP_DEFLATED) as z:
        z.writestr("mimetype", b"application/epub+zip", compress_type=ZIP_STORED)
        z.writestr("META-INF/container.xml", CONTAINER)
        z.writestr(PACKAGE, OPF.format(title=title, uid=title.replace(" ", "-"),
                                       href=href, media=media, spine=spine))
        z.writestr("OPS/nav.xhtml", NAV)
        if include_chapter:
            z.writestr("OPS/text/first.xhtml", chapter.format(title=title))


def invalid_books(folder):
    """Each of these is a regular .epub file, none represents readable EPUB content."""
    fake = folder / "Only a name.epub"
    fake.write_text("not a ZIP")
    not_epub = folder / "Renamed zip.epub"
    with ZipFile(not_epub, "w") as z:
        z.writestr("doc.txt", TITLE)
    broken = {"Empty spine": {"spine": ""},
              "Unknown idref": {"spine": '<itemref idref="no-such-id"/>'},
              "Missing second idref": {"spine": '<itemref idref="chapter"/><itemref idref="missing"/>'},
              "No chapter": {"include_chapter": False},
              "False document": {"chapter": "<metadata><body>Not XHTML</body></metadata>"},
              "Unreadable document": {"chapter": "<html>unterminated"},
              "Empty chapter body": {"chapter": CHAPTER.replace("The lamp by the harbour.", "")},
              "Missing chapter image": {"chapter": CHAPTER.replace("The lamp by the harbour.", '<img src="missing.jpg"/>')},
              "Remote chapter image": {"chapter": CHAPTER.replace("The lamp by the harbour.", '<img src="https://example.invalid/page.jpg"/>')},
              "Audio only": {"media": "audio/mpeg"},
              "Remote item": {"href": "https://example.invalid/chapter.xhtml"},
              "Escaping reference": {"href": "../../outside.xhtml"}}
    for name, options in broken.items():
        make_book(folder / (name + ".epub"), **options)
