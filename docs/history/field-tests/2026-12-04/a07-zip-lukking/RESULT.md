# A07: Separat lukking av «Listi: Edit archive file»

**Bestått.** Etter ett klikk på den synlige knappen **Keep copy and close** forsvant bare Listis arkivredigeringsvindu. Filpanelet ble stående i `original (edited).zip!/documents`, og StyledEdit beholdt dokumentet `note.txt` åpent. [Knapp før klikk](button.png) · [Umiddelbart etter](after.png) · [Gjenværende filpanel](browser-after.png).

[Forrige A07](../a07-zip-installed/RESULT.md) bekreftet ZIP-redigering, men ikke separat lukking. Denne gangen ble én redigert søskenkopi lagret som forberedelse, og filpanelet satt til den lagrede kopien før lukkingen. Før klikket svarte Listi med to vindustitler: «documents · Listi» og «Listi: Edit archive file». Etter klikket svarte bare «documents · Listi»; panelet hadde samme arkivsti og PathReady=true. [Installert pakke og binærfil](install.log) · [Førmåling](setup.log).

En separat prosess åpnet originalarkivet, den redigerte ZIP-kopien og den private arbeidsfilen etter lukkingen. SHA-256, inode og endringstid var uendret fra rett før klikket for alle tre. Arbeidsfilen og medlemmet i søskenkopien inneholdt de samme 17 bytene (`A07 close check.` med LF). Originalmedlemmet og kontrollmedlemmet beholdt sine opprinnelige byte; begge arkiver besto CRC-kontroll. Ingen tredje ZIP ble opprettet. [Tilbakelesing og vindusliste](readback.log).

En ekstra skriptforespørsel om SourceSelection for et virtuelt arkivmedlem ga ikke en lesbar sti. Den var ikke brukt som bevis for lukking: vinduslisten, arkivstien, skjermbildene og byteavlesingen ble kontrollert separat, uten å gjenta klikket eller lagre arkivet på nytt. Prøven gjelder lukking etter fullført lagring, ikke avbrudd under lagring.

**Tilbakelevering:** 58 % ukekvote igjen ved start, 4,3 GB ledig rotplass. Gjest 35269 er av uten ACPI, prøvelaget er fjernet og leasen ledig. Alle 42 originalledd var skrivebeskyttet; kjedemanifest, filidentiteter og gatewaystatus var uendret. Backup urørt. Ingen bygg eller publisering. [Startkontroll](pre-execution-nodes.log) · [Sluttkontroll](final-nodes.log) · [Kjørelogg](run.log).
