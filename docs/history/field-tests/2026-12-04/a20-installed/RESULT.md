# A20: Lydbokmerke ved gjenåpning og flytting

**Samme plassering: bestått. Etter flytting: fremdriften fulgte ikke med.** Prøven gjelder installert Listi 18caf18 og Audiobooks-vinduets deleliste, ikke den ordinære spillerens kø. Tidligere A20-bevis var den native folder-playback-prøven.

En syntetisk lydbok hadde to forskjellige WAV-filer, hver med 14 sekunder mono PCM ved 8 kHz. I View > Audiobooks… viste listen først Part 1 og deretter Part 2. Vi valgte Part 2, skrev 0:00:05.250 og brukte Save bookmark.

| Hendelse | Valgt del og tid i Listi | Uavhengig kontroll |
|---|---|---|
| Lukket og gjenåpnet Audiobooks på samme bibliotek | Part 2, 0:00:05.250, In progress | Skrivebeskyttet SQLite-avlesing viste opprinnelig Part 2-sti med 5250 ms. |
| Valgte Play from time | Tiden sto på 0:00:05.250. «No audio output is available.» | Ingen ny fremdrift i databasen. Hørbar avspilling og automatisk overgang mellom deler er ikke verifisert. |
| Lukket vinduet, flyttet hele lydbokmappen til en ny undermappe på samme BFS-volum og åpnet samme bibliotek igjen | De samme to delene var tilgjengelige, men Part 1 var valgt på 0:00:00, Not started | Begge filene hadde identiske inoder og SHA-256 før og etter flytting. Den eneste lagrede prøveraden pekte fortsatt til den gamle Part 2-stien med 5250 ms. |

[Fasit og bokmerke etter gjenåpning](saved.log) · [Avspillingsforsøk](play.log) · [Avlesing etter flytting](moved.log) · [Skjermbilde etter flytting](moved.png). Første forsøk på å sette feltet med hey-verdien 5.250 ble avvist av skriptingsgrensesnittet før lagring; tidsstrengen 0:00:05.250 ble deretter brukt. Ingen endring av lydoppsettet.

[Pakke og apphash](install.log). 65 % ukekvote igjen ved start. 42 originalledd skrivebeskyttet før CPU-start. Gjest 35269 er av etter QMP-avslutning uten ACPI, prøvelaget fjernet og leasen ledig. Kjedemanifest, filidentiteter og gatewayens PID/omstartsteller er uendret. [Startkontroll](pre-execution-nodes.log) · [Tilbakelevering](run.log). Ingen bygg eller publisering.
