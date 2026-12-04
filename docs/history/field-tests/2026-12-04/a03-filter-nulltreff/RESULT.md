# A03: Hurtigfilter uten treff etter tidligere filvalg

**Menyvalget kan brukes, men det overfører ingenting. Etter Clear filter er ingen filer valgt.** Prøvd i installert Listi 0.38.2-1, bygg 18caf18164e7, i et lokalt Details-panel med Literal-filter. [Pakke og app](install.log). [Tidligere modellprøve](../a03-filter-selection/RESULT.md) dekket null treff, men ikke denne installerte menyflyten.

| Handling | Observert i panelet og via SourceSelection |
|---|---|
| Klikk på Chosen.txt | Bare Chosen.txt valgt, av tre filer. [Før](selected.log) |
| Sett filteret til not-present-307 | «No names match the filter», ingen valgte stier allerede før menykommandoen. [Åpen meny](menu.png) · [Avlesing](menu.log) |
| Velg Select > Use filter as selection | Aktiv kommando, men «No selectable local matches. Filter and selection unchanged.» Filterteksten sto igjen, utvalget var tomt. [Aktivering og avlesing](action.log) |
| Klikk Clear filter | Alle tre filer synlige, «0 selected / 3 entries». Chosen.txt ble ikke valgt igjen. [Skjermbilde](cleared.png) · [Utvalg og filbyte](cleared.log) |

En tidlig måling ventet på talltekst for null treff; panelet viste i stedet «No names match the filter». Den faktiske statusen ble lest i samme forsøk, uten å gjenta filtreringen. Alle prøvefilene hadde forventet navn og innhold etterpå.

**Tilbakelevering:** 58 % ukekvote og 4,3 GB ledig rotplass før start. Gjest 35269 av uten ACPI, prøvelag fjernet og lease ledig. De 42 originalleddene var skrivebeskyttet; kjedemanifest, filidentiteter og gatewaystatus var uendret. Backup urørt; ingen bygg eller publisering. [Start](pre-execution-nodes.log) · [Slutt](final-nodes.log) · [Kjørelogg](run.log).
