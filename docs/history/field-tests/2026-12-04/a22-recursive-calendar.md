# A22: Eksplisitt fotokalender med undermapper

**Bestått i lokal Haiku-kandidat.** Standardkommandoen Listi > Photo calendar… viste fortsatt bare bilder direkte i den åpne mappen. Den nye kommandoen Listi > Photo calendar including subfolders… åpnet et eget kalendervindu med relative bildestier. Valget endret ikke neste vanlige kalender eller filpanelet.

| Fra samme rotmappe | Fasit | Observert |
|---|---|---|
| Standardkalender | Kun Frame.png i roten | 1 bilde, rød forhåndsvisning |
| Kalender med undermapper | Frame.png, Trip/Frame.png, Trip/North/Frame.png | 3 bilder i Unknown. Valg av de tre radene viste henholdsvis rødt, grønt og blått. |
| Ny standardkalender | Kun rotbildet igjen | 1 bilde, rødt |

Ingen sammenblanding av like filnavn, ingen treff på tekstfilen, ingen gjennomgang av lenken til ekstern mappe med gult kontrollbilde eller lenkesløyfen tilbake til roten. En separat prosess sammenlignet kildenes navn, inoder, endringstider, filhasher og lenkemål med førtilstanden. På verten ble de tilbakeleverte PNG-bildene dekodet uavhengig og sammenlignet med skjermbildene: alle 6144 fasitpiksler for valgt bilde stemte i hver visning.


Den utvidede  besto også med JPEG-bilder, EXIF-gruppering og like filnavn på ulike nivåer. Den bekreftet blant annet seks bilder i standardvisning, sju ved rekursjon og seks ved ny standardåpning. Stor samling, visuell likhet og fysisk flyttbart volum er ikke testet.

**Kandidat:** Avgrenset native bygg på base 18caf18164e7. Appens inngang, hovedvindu, meny og fotokalender ble kompilert og lenket mot uendrede deler av installert Listi. Normal brukerflyt ble prøvd fra appmenyen; ingen fullbygg, ny HPKG eller produktpublisering.  ·  · .

63 % ukekvote igjen ved start, over 10 % reserve. Rot hadde 4,4 GB ledig. Eksisterende gjest 35269 er av uten ACPI, prøvelaget er fjernet og leasen er ledig. Alle 42 originalledd var skrivebeskyttet. Kjedemanifest, filidentiteter og gatewaystatus var uendret. Ingen backupendring, restart eller Syncthing.  · .
