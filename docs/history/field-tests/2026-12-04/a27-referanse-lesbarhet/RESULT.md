# A27: Lesbarhet i terminal og i installert Listi

**Ved 80 kolonner og 24 rader kunne begge navnene og utfallene leses i ett terminalbilde uten rulling.** Hvert filnavn var 101 ASCII-tegn. Begynnelsen av navnet sto på én rad; endelsen som skilte filene og statusen sto sammen på neste. Det var terminalen som brøt linjen, ikke sha256sum som forkortet navnet. Ingen tallfestet terminalbredde ble funnet i oppdraget eller tidligere A27-bevis; 80 × 24 er måleprofilen her, ikke en likhet i pikselbredde med Listi.

| Referanse på verten | Synlig på fortsettelsesraden |
|---|---|
| Intakt fil | `026-12-04-control.txt: OK` |
| Manglende fil, årsak | `reference-2026-12-04-missing.txt: No such file or directory` |
| Manglende fil, resultat | `026-12-04-missing.txt: FAILED open or read` |

**Steg:** Fra prøvemappen kjørte vi én `sha256sum -c check.sha256` (GNU coreutils 9.7, C-lokale). Ingen ekstra handling var nødvendig for å lese statusene eller advarselen om én uleselig fil. En separat `echo "$?"` viste returkode 1. [Faktiske terminalrader](terminal-80.txt) · [Samme terminalbilde med myke linjeskift slått sammen, manifest og byteavlesing](kontroll.txt).

**Byteutfall:** Begge referanseverdiene var identiske med [den installerte A27-prøvens manifest](../a27-manglende-fil/open.log); bare filnavnene var lengre. Etter kontrollen manglet den ene filen fortsatt. Den intakte filens 13 byte (`696e746163742041323700ff0a`) og manifestet var uendret.

**Listi, gjenbrukt bevis:** I installert bygg `18caf18164e7` åpnet brukeren **Files > Verify SHA-256 manifest**. Standardvinduet viste de korte filnavnene og «1 of 2 entries match». For å knytte resultatene til filene markerte brukeren andre rad og rullet tabellen horisontalt: første rad viste **Match**, andre **Missing**. [Navn og radvalg](../a27-manglende-fil/filenames.png) · [Resultatkolonne](../a27-manglende-fil/status-rows.png). Dette er GUI-rulling mellom kolonner, ikke terminalens linjebryting. Lange navn ble bare prøvd på verten.

Tidligere A27 hadde en sha256sum-kontroll med korte navn, men ingen terminalmåling med lange navn. Ingen gjest ble startet. 57 % ukekvote og 4,3 GB ledig på rot før start; midlertidig prøvemappe og privat terminaløkt er fjernet. Ingen publisering.
