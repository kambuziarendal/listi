# A10: Følger et statusmerke med filinnholdet?

**Nei for Board status i installert Listi 18caf18.** I Details høyreklikket vi Original.bin og valgte **Set board status > Done**. En uavhengig avlesing med catattr fant «Done» i BFS-attributtet Listi:Status. Et tidligere forsøk med simulert dra-og-slipp ga ingen lagret status; konklusjonen bygger på det bekreftede menyvalget. [Meny](submenu.png).

Deretter opprettet prøven en ny lokal fil fra kun originalens innholdsbyte, uten å overføre filattributter. Filene hadde forskjellige inoder, identisk SHA-256 og de samme 23 bytene, inkludert nullbyte og FF. Originalen hadde fem attributtbyte; kopien hadde null. **I samme Details-visning viste Listi «Done» på originalen og «Draft» på kopien.** Draft var en vist standardverdi, ikke et lagret merke på kopien. [Begge radene](after.png) · [uavhengig fil- og attributtavlesing](bytes.log).

Begge filene lå på BFS for å isolere fravær av attributter fra forskjeller i volumdriver. Dette er ikke en test av Listis vanlige BFS-til-BFS-kopi, eller av overføring til et bestemt fremmed filsystem. Prøven gjelder Board status, ikke tagger innebygd i mediefiler.

[Installert pakke og app](install.log). 68 % ukekvote igjen før start. Gjest 35269 brukte ett disponibelt skrivelag over 42 skrivebeskyttede originalledd. [Kontroll før CPU-start](pre-execution-nodes.log) · [tilbakelevering](run.log). Ingen bygg eller publisering.
Etterkontroll: gjesten er avslått uten ACPI, skrivelaget fjernet og leasen ledig. Kjedemanifest, filidentiteter og gatewayens PID/omstartsteller er uendret.
