# A21: Albumvisning og eksport av valgte musikkspor

**Bestått i installert Listi 18caf18.** To syntetiske WAV-filer på ett sekund hadde innebygde RIFF INFO-felt for album, artist, tittel og spornummer. Filnavnene sorterte motsatt av spornumrene. Begge originalene var uten BFS-attributter.

| Spor etter metadata | Filnavn | Tittel | Testtone |
|---|---|---|---|
| 1 | Z tone.wav | First tone | 220 Hz |
| 2 | A tone.wav | Second tone | 330 Hz |

View > Album view viste A21 Signals, sporartisten A21 Ensemble og begge titlene i sporrekkefølge. Begge spor ble valgt. Export Selected Tracks åpnet lagringsdialogen. En første avlesing mens dialogen fortsatt var åpen fant ingen eksport. Etter klikk på Save viste Listi «Playlist saved.»

En separat prosess åpnet album.m3u8 og sammenlignet alle 72 byte med fasiten: EXTM3U-hode og begge absolutte stier i sporrekkefølge, med LF etter hver linje. Listen eksporterer referanser, ikke kopier av lyd eller separate taggfelter. Begge originalenes SHA-256, inode, endringstid og attributtliste var identiske før og etter. Prøven dekker lokal metadataavlesing og spillelisteeksport, ikke nettgjenkjenning, avspilling eller skriving av tagger.

[Albumvisning](album.png) · [Begge spor valgt](picker.png) · [Etter lagring](exported.png) · [Eksportfil](album.m3u8) · [Fasit og prøveoppsett](probe.py) · [Førverdier](originals.json) · [Uavhengig tilbakelesing](readback.log) · [Pakkekontroll](install.log).

OpenClaw rapporterte 65 % ukekvote igjen før start, over reserven på 10 %. Eksisterende gjest 35269 kjørte med ett avgrenset prøvelag. Alle 42 originalledd var skrivebeskyttet før CPU-start. Gjest av uten ACPI, prøvelaget fjernet, lease ledig, uendret kjedemanifest, filidentiteter og gatewaytilstand. Ingen backupoperasjon, bygg, restart, Syncthing eller publisering. [Lagringskontroll](pre-execution-nodes.log) · [Tilbakelevering](run.log).
