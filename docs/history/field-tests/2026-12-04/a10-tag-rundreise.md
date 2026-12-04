# A10: Beholdes Board-status ved vanlig Listi-kopiering?

**Bestått i installert Listi 0.38.2-1, QA-bygg 18caf18164e7.** Etter **Files > Copy Left → Right** viste File Board i målmappen `Card.bin` under **Done (1)**, akkurat som i kildemappen. Draft og In review var tomme i begge. [Board i kilden](source.png) · [Board i målet](destination.png) · [Kopikommando](copy.log) · [Pakke og kjørbar fil](install.log).

[Forrige A10](../a10-tag-portabilitet/RESULT.md) opprettet en ny fil av innholdsbytene alene. Her ble kun kildefilen forberedt med et native Done-attributt. Målmappen var tom, og Listi utførte selve kopieringen mellom to mapper på samme BFS-volum. Målet ble deretter åpnet separat i File Board.

| Uavhengig avlesing | Kilde før og etter | Kopi |
|---|---|---|
| Innhold | 22 byte, inkludert 00 og FF | Identisk byte for byte |
| BFS-attributt Listi:Status | Text, 5 byte: 44 6f 6e 65 00 | Samme type, lengde og verdi |
| Volum og inode | 3 / 5722925 | 3 / 8563297 |

En separat gjesteprosess leste begge filene, sammenlignet dem med de kjente prøvebytene og leste attributtet med catattr og listattr. Kildens inode, endringstid, attributt og innhold var uendret. Målet inneholdt nøyaktig én fil. [Råavlesing med SHA-256](readback.log). Prøven gjelder Board-status og kopiering innen samme BFS-volum, ikke andre filsystemer.

**Tilbakelevering:** 59 % ukekvote igjen ved start, 4,3 GB ledig på rot. Gjest 35269 er av uten ACPI, det eneste skrivbare prøvelaget er fjernet og leasen kontrollert ledig. Alle 42 originalledd var skrivebeskyttet, og kjedemanifest og filidentiteter var uendret etterpå. Gatewayens PID og omstartsteller var uendret. Ingen backupendring eller publisering. [Før start](pre-execution-nodes.log) · [Før avslutning](final-nodes.log) · [Tilbakelevering](run.log).
