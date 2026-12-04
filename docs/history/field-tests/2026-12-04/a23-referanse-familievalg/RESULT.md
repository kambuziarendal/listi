# A23: Manuelt familievalg i Tracker

**Tracker kopierte nøyaktig de valgte filene.** På samme [datasett som Listi-kandidaten](../a23-familievalg/RESULT.md) ga ett vanlig klikk bare DNG-filen. For å få med familien la vi manuelt til to ikke-sammenhengende rader. Ingen Listi-måling ble gjentatt.

| Prøve | Handling i Tracker | Filer lest tilbake fra tomt mål etter kopiering |
|---|---|---|
| [Enkeltvalg](single.png) | Klikk Frame017.dng, Alt+C, åpne Copies-single, Alt+V. | Bare Frame017.dng (1192 byte). |
| [Familievalg](family.png) | Tilbake i Source var DNG fortsatt valgt. Alt+klikk på Frame017.JPG, så Alt+klikk på Frame017.XmP. Alt+C, åpne Copies-family, Alt+V. | [Resultat](copied.png): Frame017.dng (1192 byte), Frame017.JPG (510 byte), Frame017.XmP (166 byte). |

Tre eksplisitte filvalg fra umarkert liste, eller to tilleggsvalg fra markert DNG. Listi-kandidaten oppnådde samme utvalg med én familiekommando etter DNG-valget. Dette sammenligner de prøvde flytene, ikke alle mulige Tracker-snarveier.

[Startlisten](start.png) hadde sju oppføringer. Ingen av de fire distraktorene fulgte med: frame017.jpg (liten f), Frame017.jpeg (symbolsk lenke), Frame017.txt eller Unrelated.jpg. En [separat gjesteprosess](readback.log) sjekket begge mål og at kildeoppføringenes innhold eller lenkemål, inode og endringstid var uendret. [Vertsavlesingen](bytes.log) sammenlignet de faktiske bytene og navnene i begge mål og kilden mot samme fixture.zip og samme sammenligningsskript som i Listi-prøven.

55 % ukekvote ved start. [Ressursvakt](resource.log), [42 skrivebeskyttede originalledd ved start](pre-execution-nodes.log) og [ved avslutning](final-nodes.log). [Kjørelogg](run.log): gjest 35269 av, disponibelt lag fjernet, kjede, filidentiteter og gatewaystatus uendret. Lease kontrollert ledig. Backup urørt; ingen ACPI, restart, ny VM, Syncthing eller publisering.
