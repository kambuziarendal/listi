# A28: Hvilken versjon kan en Tracker-bruker lese?

**Trackers filinfo viser programversjon 5.2.1. I samme vindu kan brukeren også lese hvilken Haiku-pakke Tracker kommer fra.** Pakkerevisjonen er ikke en egen kildekode-ID for Tracker. Ingen utklippstavleoperasjon ble brukt.

| Vanlig brukerflyt | Hva skjermen viste |
|---|---|
| Åpne systemmappen, [marker Tracker](selected.png) og bruk Alt+I (Get info) | [Information](info.png) viste «Version: 5.2.1», og beskrivelsen gjentok «Tracker 5.2.1». Ingen bygg-ID på denne fanen. |
| Velg [Attributes](attributes.png), dobbeltklikk høyrekanten av kolonneoverskriften Value slik at hele verdien får plass | [SYS:PACKAGE](package.png) var `haiku-r1~beta6_hrev59866_79-1`. SYS:PACKAGE_FILE var `haiku-r1~beta6_hrev59866_79-1-x86_64.hpkg`. Dette identifiserer systempakken som leverte filen. |
| Som kryssjekk: åpne Haikus systeminformasjon (AboutSystem) | [About Haiku](about-haiku.png) viste systemversjon `hrev59866+79`, `R1/beta6 (x86_64)`. Dette er Haikus bygg, ikke Trackers programversjon. |

**Listi til sammenligning:** Det [eksisterende About-bildet](../a28-installed/about.png) viser både `Listi 0.38.2-1` og `Build: source 57058472ac20fa12, 18caf18164e7 (clean)` i samme vindu. Ingen ny Listi-prøve. De undersøkte Tracker-visningene viste ingen tilsvarende Tracker-spesifikk kilderevisjon; dette er ikke en påstand om alle diagnostikkverktøy.

**Prøvevilkår:** 55 % ukekvote før start. Eksisterende gjest 35269, kun disponibelt skrivbart lag. [Ressursvakt](resource.log), [42 skrivebeskyttede originalledd før start](pre-execution-nodes.log) og [ved avslutning](final-nodes.log). [Tilbakelevering](run.log): gjest av, prøvelag fjernet, kjede og filidentiteter uendret, gatewaystatus uendret, lease kontrollert ledig. Ingen ACPI, restart, Syncthing eller publisering. Backup urørt.
