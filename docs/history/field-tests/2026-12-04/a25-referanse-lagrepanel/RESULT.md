# A25: StyledEdit-lagring fra home uten favoritt

**Fire mappevalg fra home**, alle ved dobbeltklikk: [a25-save-qa](folder1.png) → [Places](folder2.png) → [Target](folder3.png) → [A25 Notes](folder4.png). I Places viste panelet både Control og Target; vi valgte Target. Ved [start i home](home.png) var dokumentet nytt og ulagret, med kontrollmappens markørfil åpen i et annet StyledEdit-vindu, som i den tidligere prøven.

| I StyledEdits Save as…-panel | Referanse uten favoritt | [Tidligere med Listi-opprettet favoritt](../a25-lagrepanel/RESULT.md) |
|---|---|---|
| Navigasjon til målet | Fire mappeåpninger med dobbeltklikk | Åpne Favorites, velg A25 Notes: ett mappevalg fra menyen |
| Inntasting og bekreftelse | Fokuser navnefeltet, erstatt standardnavnet med report.txt, klikk Save én gang | Skriv report.txt i det markerte navnefeltet, klikk Save én gang |
| Faktisk resultat | 21 byte på riktig sti, ingen kopi i kontrollmappen | Samme sti og identiske 21 byte; ingen kopi i kontrollmappen |

Ingen sti ble tastet. Tabellen teller navigasjon i selve lagrepanelet, ikke klargjøring av dokumentet eller engangsoppretting av favoritten. Referansen brukte bare standard Haiku/StyledEdit. Ingen Listi-kjøring; A25 Notes-favoritten fantes ikke, og de eksisterende favorittene var uendret.

**Byteavlesing:** En separat prosess listet begge mapper og åpnet alle filene. `Target/A25 Notes/report.txt` inneholdt nøyaktig `A25 save panel 4179.` med LF (21 byte, SHA-256 `61ee6556bb8f63d7838bde331718d7b1fb88e055e1572711c11fcf24b199facd`). `Control/A25 Notes` inneholdt bare sin opprinnelige marker.txt. [Førtilstand](setup.log) · [Før Save](named.png) · [Navn og filbyte etter lagring](readback.log).

**Tilbakelevering:** 56 % ukekvote og 4,3 GB ledig rotplass før start. Gjest 35269 av, prøvelag fjernet og lease ledig. Alle 42 originalledd var skrivebeskyttet; kjedemanifest, filidentiteter og gatewaystatus uendret. Backup urørt. Ingen ACPI, restart, Syncthing eller publisering. [Startkontroll](pre-execution-nodes.log) · [Sluttkontroll](final-nodes.log) · [Kjørelogg](run.log).
