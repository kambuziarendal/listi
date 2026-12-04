# A25: Lagre et nytt StyledEdit-dokument via en Listi-favoritt

**Bestått i installert Listi 0.38.2-1, bygg 18caf18164e7.** Favoritten virket i StyledEdits **Save as…**-panel. Dokumentet ble lagret i målmappen uten å taste en sti. [Tidligere A25](../a25-installed/RESULT.md) gjaldt bare åpning.

1. I Listi åpnet vi `Places/Target/A25 Notes`, valgte **Listi > Add to Haiku file panel favorites…** og bekreftet standardnavnet. En separat avlesing viste at favoritten pekte på målmappens inode. Kontrollmappen het også `A25 Notes`, men lå under `Places/Control`. Begge inneholdt hver sin `marker.txt`. [Favorittavlesing](favorite.log)
2. I StyledEdit, med kontrollmappens markørfil allerede åpen, valgte vi **File > New**, satte inn prøveinnholdet i `Untitled 1` og valgte **File > Save as…**. Panelet åpnet i home. [Editorlogg](editor.log)
3. I lagrepanelet valgte vi **Favorites > A25 Notes**, skrev bare filnavnet `report.txt` og klikket **Save** én gang. [Favorittmeny](favorites.png) · [Målmappe og filnavn før lagring](named.png)

**Uavhengig sluttkontroll:** `Target/A25 Notes/report.txt` inneholdt nøyaktig 21 byte: `A25 save panel 4179.` fulgt av LF. `Control/A25 Notes` inneholdt fortsatt bare `marker.txt`. Begge markørfiler og de to tidligere favorittene var uendret. [Filstier og eksakte byte](readback.log) · [Installert pakke](install.log).

**Tilbakelevering:** 56 % ukekvote og 4,3 GB ledig rotplass før start. Gjest 35269 er av uten ACPI, prøvelaget er fjernet og leasen er ledig. Alle 42 originalledd var skrivebeskyttet; kjedemanifest, filidentiteter og gatewaystatus var uendret. Backup urørt. Ingen restart, Syncthing eller publisering. [Startkontroll](pre-execution-nodes.log) · [Sluttkontroll](final-nodes.log) · [Kjørelogg](run.log).
