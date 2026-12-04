# A05: Undo av vanlig omdøping når det gamle navnet er opptatt

**Installert Listi 0.38.2-1 (QA-bygg 18caf18164e7) avviste Undo uten å overskrive noen av filene.** I et vanlig filpanel ble A.txt omdøpt til B.txt med Files > Rename. En separat prosess opprettet deretter en annen A.txt i samme mappe, uten å legge en ny handling i Listis angrehistorikk. Filene var like store, men hadde forskjellig innhold og inode. [Omdøping](rename.log) · [Før Undo](collision.log) · [Menyvalg](undo-menu.png).

**Hva brukeren så:** Files > Undo rename: B.txt ga et varsel i hovedvinduet, ikke en dialog med valg om å overskrive. Listi viste «File history refused: the destination is occupied or unavailable: /boot/home/a05-collision-qa/Undo collision/A.txt» og «Undo rename: 0 completed, 0 skipped, 1 errors». Begge navn var fortsatt synlige. [Skjermbilde av avslaget](activated.png).

| Fil etter Undo-forsøket | Uavhengig leste byte (heksadesimalt) | BFS-inode |
|---|---|---:|
| A.txt, den nye filen på det gamle navnet | 41 30 35 20 73 65 70 61 72 61 74 65 00 fe 0a | 3324951 |
| B.txt, den omdøpte originalen | 41 30 35 20 6f 72 69 67 69 6e 61 6c 00 ff 0a | 3324950 |

En ny gjesteprosess listet mappen og åpnet alle filene etter avslaget. Nøyaktig disse to filene var til stede; byte, SHA-256, inode og endringstid var uendret fra rett før Undo. [Avlesing etter avslaget](final-read.log).

Første museforsøk lukket menyen uten synlig Undo-kvittering. Etter kontroll av begge filer og at riktig Undo-valg var aktivt, ble samme menyoppføring aktivert via Haikus menyskripting. Konklusjonen bygger på [bekreftet menyaktivering](undo-invoke.log), det viste avslaget og påfølgende byteavlesing. Ingen Redo ble utført. [Tidligere prøve uten navnekollisjon](../a05-rename-undo-installed/RESULT.md) · [Installert pakke og program](install.log).

**Tilbakelevering:** 58 % ukekvote igjen og 4,3 GB ledig på rot før start. Gjest 35269 er av uten ACPI, prøvelaget er fjernet og leasen ledig. Alle 42 originalledd var skrivebeskyttet; kjedemanifest, filidentiteter og gatewaystatus var uendret. Backup urørt. Ingen bygg eller publisering. [Startkontroll](pre-execution-nodes.log) · [Sluttkontroll](final-nodes.log) · [Tilbakelevering](run.log).
