# A02: Lagret sammenligning med ombyttede mapper, installert Haiku

**Bestått.** Etter at Listi ble avsluttet og åpnet igjen med mappene i motsatt rekkefølge, knyttet sammenligningen de lagrede SHA-256-verdiene til riktig fysisk mappe. Den forrige installerte A02-prøven viste «Earlier changes are unknown» ved ombytting. Prøven for selve rettelsen var tidligere kjørt på Linux, ikke i installert Haiku.

## Installert kandidat og handling

På eksisterende Haiku 35269 ble den samme HPKG-en som ved A18-kvalifiseringen hentet fra pakkesystemets bevarte tilstand. Ingen ombygging. Ren revisjon **18caf18164e7db5f2f7523fa4b6f18b18547febc**, etterkommer av bd46113. Etter installasjon med pkgman var SHA-256 for HPKG **c5932bc316f2c3b0c8e1335341ec084dbb9a4bdda60d925dfbe745f9a8c84cca**, for installert Listi **762259a18da26aba90b32f6dcf39b687e438de38f213ada2bf879a27cb866d79** (installasjonslogg).

Prøven brukte appens vanlige menyelement **View > Compare folders...**, knappen **Compare with SHA-256** og **Save baseline for this pair** via Haikus grensesnittskripting. Først ble grunnlaget lagret med venstre mappe Left og høyre mappe Right. Etter separate endringer i prøvefilene ble Listi startet på nytt hver gang:

| Panelrekkefølge | Bare venstre endret | Bare høyre endret | Tidligere paret, mangler nå |
| --- | ---: | ---: | --- |
| Left, Right | 2 | 1 | 1 til venstre, 0 til høyre |
| Right, Left | 1 | 2 | 0 til venstre, 1 til høyre |

Begge sammenligningene viste fortsatt én tosidig konflikt. Kontroll av hele filutvalget bekreftet uendrede filidentiteter, innhold og endringstider etter lesing. Lagret grunnlag var byteidentisk. Da prøven erstattet den fysiske høyremappen med en ny mappe under samme navn, meldte Listi korrekt at tidligere endringer var ukjente. Ingen kopiering ble bestilt.

Faktisk grensesnitt og etterkontroll, skjermbilde etter ombytting. Første forsøk nådde de forventede tallene, men Haikus skjermbildeverktøy returnerte 24 (logg). Den fullførte prøven brukte QMP-skjermbilde i stedet; ingen produktendring.

## Tilbakelevering

Samme gjest med et lite midlertidig skrivelag. QMP viste alle 42 originalledd som skrivebeskyttet før første gjesteinstruksjon, og vertsprosessens fildeskriptorer bekreftet det uavhengig. Ingen ACPI, panikkprøve, BFS-reparasjon, bygg eller stor kloning. Etter QMP-avslutning ble laget fjernet. Pakkeendring, prøvefiler og innstillinger fantes kun i kontrollvisningen. Gjest av, port 35269 uten lytter og låsen ledig. Kjedetopologi, alle 42 lags enhet, inode, størrelse, mtime og ctime stemte mot forrige hashverifiserte kontroll både før og etter. Ingen ny full hashlesing eller oppstart på originalen. Gatewayens PID og omstartsteller var uendret; backupen ble ikke berørt. Kjøring, forbruk av skrivelag, ressursmålinger.
