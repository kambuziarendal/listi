# A26: Installert Listi uten Refresh

**Refresh var ikke nødvendig.** I installert Listi 0.38.2-1 (bygg 18caf18164e7, [verifisert binær](install.log)) oppdaterte det aktive Literal-filteret `match-` seg uten brukerhandling. Samme mappe, navn, filbyte og eksterne oppretting/sletting som i [Tracker-referansen](../a26-referanse-filter/RESULT.md).

| Passivt skjermbilde | Synlige treff |
|---|---|
| [Før endring](before.png) | match-old.txt, match-stays.txt |
| [Straks etter endring](passive-0.png) | match-old.txt, match-stays.txt |
| [Ved 5 sekunder](passive-5.png) | match-new.txt, match-stays.txt |
| [Ved 15 sekunder](passive-15.png) | match-new.txt, match-stays.txt |

[Monoton tidsmåling](timing.log) fra retur av [ekstern endringskommando](external.log). Siste skjermavlesing sluttet ved 15,143 s. Dette er stikkprøver, ikke en eksakt oppdateringstid. Det var ingen inndata til Listi mellom endringen og siste skjermbilde. Ingen Refresh ble utført.

Først etter siste bilde brukte vi Select All for å [lese begge viste stier og sammenligne med en separat katalog- og byteavlesing](readback.log). Begge traff. Den uendrede control.txt lå på disk med avsluttende nullbyte, men var ikke synlig. Begge programmer viste altså riktig resultat uten manuell oppfriskning i denne prøven.

55 % ukekvote ved start. [Ressursvakt](resource.log), [42 skrivebeskyttede originalledd før start](pre-execution-nodes.log) og [ved avslutning](final-nodes.log). [Kjøreloggen](run.log) bekrefter avslått gjest, fjernet prøvelag og uendret kjede. Filidentiteter og gatewaystatus sammenlignet uendret; lease kontrollert ledig. Backup urørt. Ingen ACPI, restart, Syncthing eller publisering.
