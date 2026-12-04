# A26: Aktivt filter i standard Haiku Tracker etter ekstern endring

**Tracker viste de riktige to filene uten manuell oppfriskning.** Forutsetningen i denne gjesten var å slå på **Enable type-ahead filtering**. Fra før sto mappen i listevisning. Med innstillingen av markerte inntasting av `match-` bare `match-old.txt`; alle tre filene forble synlige. [Utgangspunkt](opened.png) · [Før aktivering](typed.png).

| Fra åpen mappe | Faktiske manuelle steg |
|---|---|
| Engangsoppsett | 5 klikk: **Window** → **Preferences…** → **Windows** → kryss av for **Enable type-ahead filtering** → lukk innstillingene. [Meny](window-menu.png) · [Av](setting-before.png) · [På](enabled.png) |
| Bruk filteret | 1 tekstinntasting: `match-` direkte i mappelisten. Bare `match-old.txt` og `match-stays.txt` var synlige. [Før endringen](filter-before.png) |
| Etter ekstern endring | **0 brukerhandlinger**: uten å taste på nytt eller velge Refresh viste Tracker `match-new.txt` og `match-stays.txt`. Statusfeltet viste fortsatt `match-`. [Etter endringen](filter-after.png) |

Opptellingen skiller oppsett fra normal bruk og teller tekstinntasting som én handling. I tillegg gjorde vi én diagnostisk inntasting før oppsett for å dokumentere forskjellen mellom markering og filtrering. Ekstern prøveendring og bevisavlesing er ikke brukerhandlinger i Tracker.

**Fasit:** Samme mappesti, navn og byte som i [Listi-prøven](../a26-oppfrisk-filter/RESULT.md). En separat prosess la til `match-new.txt` og fjernet `match-old.txt`. En ny katalogavlesing bekreftet at treffene stemte med skjermbildet. Den uendrede `control.txt` lå fortsatt på disk, men var skjult av filteret. [Ekstern endring](external.log) · [Alle filbyte etterpå](readback.log).

Begge programmer viste samme treff på dette datasettet. Listi-prøven målte resultatet **etter** eksplisitt Refresh; den viste ikke om Listi trengte Refresh. Ingen konklusjon om øvrige filterregler, oppdateringstid eller andre visninger.

**Tilbakelevering:** 56 % ukekvote og 4,3 GB ledig rotplass før start. Kun eksisterende gjest 35269 på disponibelt prøvelag. Gjest av, lag fjernet og lease ledig. De 42 originalleddene var skrivebeskyttet; kjedemanifest, filidentiteter og gatewaystatus var uendret. Backup urørt. Ingen ACPI, restart, Syncthing eller publisering. [Startkontroll](pre-execution-nodes.log) · [Sluttkontroll](final-nodes.log) · [Kjørelogg](run.log).
