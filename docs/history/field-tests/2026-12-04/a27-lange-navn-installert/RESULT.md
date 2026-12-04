# A27: Lange navneendelser og SHA-256-status i installert Listi

**Ett horisontalt drag etter åpning var nok til å lese begge navneendelsene og statusene samtidig.** I standardvinduet til installert Listi 0.38.2-1, bygg 18caf18164e7, viste **Files > Verify SHA-256 manifest** først «Not verified: 1 of 2 entries match.» Begge rader viste samme avkortede navnebegynnelse; verken den skillende endelsen eller resultatet var synlig. [Ved åpning](start.png).

På et skrivebord på 1280 × 800 dro vi tabellens horisontale rullehåndtak ca. 47 piksler til høyre én gang. I samme vindusbredde, uten radvalg, ny verifisering eller vindusendring, ble dette lesbart på samme rad:

| Synlig navneendelse | Result |
|---|---|
| 04-control.txt | Match |
| 04-missing.txt | Missing |

[Etter ett drag](aligned.png). Dette identifiserte begge filer i prøven, men viste ikke alle 101 tegn samtidig med status. [Vertens 80-kolonners referanse](../a27-referanse-lesbarhet/RESULT.md) viste endelse og status på fortsettelseslinjene uten rulling. Det er to ulike visninger, ikke en generell rangering.

**Byteutfall:** [Manifestet](reference.sha256) var byteidentisk med referansen: 336 byte, SHA-256 `72635ae2159b1773221184fde9a9312079ef77cbeb534c60263098f6cb316e05`. Begge ASCII-navn var 101 tegn. Etter visningen leste en separat prosess katalogen og filene: kontrollfilens 13 byte var fortsatt `696e746163742041323700ff0a`; den manglende filen var ikke opprettet. Manifest og kontrollfil beholdt innhold, inode og endringstid. Uavhengig sha256sum -c bekreftet OK og «No such file or directory», returkode 1. [Før](open.log) · [Etter](readback.log) · [Installert pakke](install.log).

**Tilbakelevering:** 56 % ukekvote og 4,3 GB ledig rotplass før start. Gjest 35269 er av, prøvelaget er fjernet og leasen ledig. De 42 originalleddene var skrivebeskyttet; kjedemanifest, filidentiteter og gatewaystatus var uendret. Backup urørt. Ingen ACPI, restart, Syncthing eller publisering. [Start](pre-execution-nodes.log) · [Slutt](final-nodes.log) · [Kjørelogg](run.log).
