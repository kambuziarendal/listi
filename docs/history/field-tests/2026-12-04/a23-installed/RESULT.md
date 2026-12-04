# A23: Kopiering av RAW-fil med JPEG- og XMP-søsken

**Delvis.** I installert Listi 18caf18 virket vanlig kopiering, men denne flyten tilbød ikke å ta med resten av filfamilien. Prøven gjelder Files > Copy Left → Right med bare RAW-filen valgt. Den utelukker ikke andre arbeidsmåter.

Fasiten var tre filer med samme grunnnavn, Frame017.dng (syntetisk 32 × 32 monokrom DNG), Frame017.jpg og Frame017.xmp (referanse til DNG-navnet), samt kontrollfilen Unrelated.jpg. Målpanelet var tomt. Vi klikket på RAW-filen og leste Listis faktiske utvalg før kopiering: én sti, Frame017.dng. Ingen manuell flervalg eller utvidelse av utvalget. Etter kopiering viste Listi «Copied Frame017.dng to Copies» og ingen ventende jobb.

| Medlem | I kilde etterpå | I mål etterpå |
|---|---|---|
| Frame017.dng | Uendret | Byteidentisk kopi |
| Frame017.jpg | Uendret | Nei |
| Frame017.xmp | Uendret | Nei |
| Unrelated.jpg (kontroll) | Uendret | Nei |

Separat gjesteprosess sammenlignet navn, SHA-256, inode og endringstid i kilden med førtilstanden. En vertsprosess leste deretter tilbake begge mappene og sammenlignet alle fem faktiske filstier og innholdshasher med fasiten. Ingen RAW-dekodertest, flytting eller omdøping inngikk.

[Fasit](expected.json) · [Førtilstand](open.log) · [Utvalg og kommando](copy.log) · [Synlig resultat](action.png) · [Gjesteavlesing](readback.log) · [Uavhengig vertsavlesing](independent.log) · [Installert pakke og binær](install.log).

65 % ukekvote igjen før start, over 10 % reserve. Gjest 35269 er av uten ACPI, prøvelaget er fjernet og leasen er ledig. De 42 originalleddene var skrivebeskyttet; kjedemanifest, filidentiteter og gatewaystatus var uendret. Ingen backupoperasjon, restart, Syncthing eller publisering. [Startkontroll](pre-execution-nodes.log) · [Tilbakelevering](run.log).
