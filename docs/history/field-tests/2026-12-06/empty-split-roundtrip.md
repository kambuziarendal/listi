# Til White: Split file → Combine file parts for tom fil

Veikart §4.3, faktisk deling og sammensetting fra lagret manifest. Tidligere lokal delingsplanprøve dekket null i forhåndsvisningen, og kombinerprøven brukte et håndlaget manifest. Her produserer SplitFile selv hele settet, og CombineFileParts leser det i en ny prosess uten originalen på kildestien.

Listi 0.38.2-1, base c334fa61b0646d9e, uendret produktkode. Før: originalfilen fantes, ingen delmappe eller utdatafil. Etter: nullbyte ga ett manifest, ingen nummererte deler og en lesbar, tom utdatafil med SHA-256 for tom strøm. Ved delstørrelse 4 ga 8 byte nøyaktig 4+4 og 9 byte 4+4+1. Driveren kontrollerte alle manifestposter mot Python hashlib, leste hver del og sammenlignet hele resultatet byte for byte. Forsøk på ny sammensetting til eksisterende mål bevarte tidligere innhold i alle tre tilfeller.

Linux, ikke Haiku/BFS. host.log:
~~~
0 B: before=no set/output; parts=0, sizes=[]; separate-process readback=0 B, SHA256=e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855
existing output preserved: output: already exists. No file was replaced.
8 B: before=no set/output; parts=2, sizes=[4, 4]; separate-process readback=8 B, SHA256=8a851ff82ee7048ad09ec3847f1ddf44944104d2cbd17ef4e3db22c6785a0d45
existing output preserved: output: already exists. No file was replaced.
9 B: before=no set/output; parts=3, sizes=[4, 4, 1]; separate-process readback=9 B, SHA256=f8348e0b1df00833cbbbd08f07abdecc10c0efb78829d7828c62a7f36d0cc549
existing output preserved: output: already exists. No file was replaced.
~~~
