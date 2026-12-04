# A28: Lese bygg-ID i About og beholde filmarkeringen

**Ja til begge deler.** I **Help > About Listi…** kan brukeren lese `Listi 0.38.2-1` og `Build: source 57058472ac20fa12, 18caf18164e7 (clean)` direkte. Det [tidligere About-bildet](../a28-installed/about.png) dokumenterer dette, uavhengig av diagnostikken som den gang ble kopiert. Linjen identifiserer bygget; den viser ikke hele pakkens SHA-256.

**Ny prøve, kun for markeringen:** I Details-panelet ble Chosen.txt valgt blant tre filer. About ble åpnet fra Help og lukket med ett klikk på **Close**, ikke **Copy diagnostic information**. Ingen ny fil ble valgt. En separat avlesing etter lukking viste at About var borte og at samme mappe og nøyaktig én valgt sti sto igjen: `/boot/home/a28-close-qa/A28-selection/Chosen.txt`. Alle tre filer hadde forventede byte. Ingen utklippstavleoperasjon ble brukt.

[Før: valgt sti](before.log) · [About med valgt rad i bakgrunnen](about.png) · [Etter Close](closed.png) · [Avlest filvalg etterpå](after.log) · [Installert pakke og program](install.log).

**Tilbakelevering:** 57 % ukekvote og 4,3 GB ledig rotplass før start. Gjest 35269 av uten ACPI, prøvelag fjernet og lease ledig. Alle 42 originalledd var skrivebeskyttet; kjedemanifest, filidentiteter og gatewaystatus var uendret. Backup urørt. Ingen bygg, restart, Syncthing eller publisering. [Startkontroll](pre-execution-nodes.log) · [Sluttkontroll](final-nodes.log) · [Kjørelogg](run.log).
