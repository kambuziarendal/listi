# A09: Beholdes valgt sortering i en ny Listi-prosess?

**Nei i denne flyten.** I installert Listi 0.38.2-1 (QA-bygg 18caf18164e7) gikk Details-panelet fra størrelsessortering tilbake til navnesortering da den samme BFS-mappen ble åpnet på nytt etter normal avslutning.

| Tidspunkt | Aktiv kolonne | Synlig rekkefølge fra toppen |
|---|---|---|
| [Før sorteringsvalget](initial.png) | Name | Alfa.txt (31 byte), Bravo.txt (9), Charlie.txt (20) |
| [Etter klikk på Size, før avslutning](before-quit.png) | Size | Bravo.txt (9), Charlie.txt (20), Alfa.txt (31) |
| [Ny Listi-prosess, samme mappe](reopened.png) | Name | Alfa.txt (31), Bravo.txt (9), Charlie.txt (20) |

**Kontroll:** Begge oppstarter brukte den installerte binærfilen og samme eksplisitte mappesti. Vi valgte Files > Quit Listi og bekreftet at prosess 491 ikke lenger eksisterte før oppstart av prosess 637. Ingen sorteringskolonne ble klikket etter gjenåpning. Skjermbildene viser både kolonnepil og filrader; rekkefølgen ble også lest gjennom Listis skriptgrensesnitt etter Select > All. Alle tre filer hadde de forventede bytene før og etter. [Pakkehash](install.log) · [Første oppstart](first.log) · [Valgt sortering](sorted.log) · [Normal avslutning](quit.log) · [Ny oppstart](second.log).

[Forrige A09](../a09-mappevisning/RESULT.md) gjaldt mappebytte innen samme prosess. Her ble ingen annen mappe besøkt og ingen prosjektøkt eksplisitt lagret eller lastet. Resultatet gjelder vanlig avslutning og gjenåpning av mappen.

**Tilbakelevering:** 59 % ukekvote igjen og 4,3 GB ledig på rot før start. Gjest 35269 er av, prøvelaget fjernet og leasen ledig. Alle 42 originalledd var skrivebeskyttet; kjedemanifest, filidentiteter og gatewaystatus var uendret. Backup urørt, ingen ACPI eller publisering. [Startkontroll](pre-execution-nodes.log) · [Sluttkontroll](final-nodes.log) · [Tilbakelevering](run.log).
