# QOI preview and conversion on installed Haiku

The installed Listi candidate from revision 28bca649905d1592 did not offer QOI output without the optional QOI translator. With QOITranslator 1.0.0 installed, the inspector and thumbnail displayed the fixture's distinctive color pattern. Conversion produced both a PNG from QOI and a QOI from PNG.

Independent decoding of each 48 × 32 output matched all 6,144 RGBA bytes of its source, including transparent and partially transparent pixels. Both originals retained their checksums. This covers the two fixtures on the private candidate, not arbitrary images or a public release.
