"""Generate Listi's original EPUB 3 test book using only the standard library."""
from pathlib import Path
from zipfile import ZipFile, ZipInfo, ZIP_DEFLATED
import struct
import zlib


def swatch(rgb):
    def chunk(kind, data):
        return (struct.pack(">I", len(data)) + kind + data
                + struct.pack(">I", zlib.crc32(kind + data)))
    rows = (b'\0' + bytes(rgb) * 160) * 80
    return (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack(">IIBBBBB", 160, 80, 8, 2, 0, 0, 0))
            + chunk(b'IDAT', zlib.compress(rows)) + chunk(b'IEND', b''))


def chapter(title, contents):
    return (f'<html xmlns="http://www.w3.org/1999/xhtml"><head><title>{title}</title></head>'
            f'<body><h1>{title}</h1>{contents}</body></html>')


with ZipFile(Path(__file__).with_name("harbour.epub"), "w") as book:
    def add(name, data):
        info = ZipInfo(name)
        if name != "mimetype":
            info.compress_type = ZIP_DEFLATED
        book.writestr(info, data)

    add("mimetype", "application/epub+zip")
    add("META-INF/container.xml", '''<container version="1.0"
 xmlns="urn:oasis:names:tc:opendocument:xmlns:container"><rootfiles>
 <rootfile full-path="book.opf" media-type="application/oebps-package+xml"/></rootfiles></container>''')
    add("book.opf", '''<package xmlns="http://www.idpf.org/2007/opf" version="3.0" unique-identifier="uid">
 <metadata xmlns:dc="http://purl.org/dc/elements/1.1/"><dc:title>Harbour log</dc:title>
 <dc:identifier id="uid">urn:listi:fixture:harbour</dc:identifier><dc:language>en</dc:language>
 <meta property="dcterms:modified">2026-01-01T00:00:00Z</meta></metadata>
 <manifest><item id="b" href="arrival.xhtml" media-type="application/xhtml+xml"/>
 <item id="a" href="voyage.xhtml" media-type="application/xhtml+xml"/>
 <item id="r" href="red.png" media-type="image/png"/><item id="u" href="blue.png" media-type="image/png"/>
 <item id="nav" href="nav.xhtml" media-type="application/xhtml+xml" properties="nav"/></manifest>
 <spine><itemref idref="a"/><itemref idref="b"/></spine></package>''')
    add("nav.xhtml", chapter("Contents", '''<nav xmlns:epub="http://www.idpf.org/2007/ops" epub:type="toc">
 <ol><li><a href="voyage.xhtml">Voyage</a></li><li><a href="arrival.xhtml">Arrival</a></li></ol></nav>'''))
    add("arrival.xhtml", chapter("Blue harbour", '<img src="blue.png" alt="Blue buoy"/><p>The boat is home.</p>'))
    add("voyage.xhtml", chapter("Red signal", '<img src="red.png" alt="Red buoy"/>' +
                                ''.join(f'<p>Watch {i}: a gull crosses the tide line.</p>' for i in range(1,54))))
    add("blue.png", swatch((0,0,255)))
    add("red.png", swatch((255,0,0)))
