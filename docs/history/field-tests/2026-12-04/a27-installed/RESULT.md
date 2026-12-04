# A27: Ny verifisering etter endret filinnhold

**Bestått for integritetskontroll og ny kontroll; begrenset synlighet i startbredden.** Konkurransematrisen viste tidligere en krasjgjenopprettingsprøve. Her brukte vi i stedet Files > Verify SHA-256 manifest og Check again i installert Listi 18caf18. Ingen krasj eller enhetsfrakobling ble fremprovosert.

Fasiten var et uavhengig generert manifest for contract.txt og control.txt. Testdriveren endret ett siffer i contract.txt fra 110 til 119 uten å endre filstørrelsen (16 byte), og skrev senere tilbake de opprinnelige bytene. Ingen av disse endringene ble gjort av Listi.

| Tilstand | Listis synlige oppsummering | Separat sha256sum -c |
|---|---|---|
| Før endring | Verified: all 2 entries match. | Begge OK |
| Etter endring, Check again | Not verified: 1 of 2 entries match. | contract.txt FAILED, control.txt OK |
| Etter tilbakeføring, Check again i samme vindu | Verified: all 2 entries match. | Begge OK |

I det smale vinduet var begge filnavn og oppsummeringen synlige, men ikke resultatkolonnen. Skjermbildet alene identifiserer derfor ikke hvilken rad som feilet. Horisontal rulling ble ikke prøvd. Den feilende filen ble identifisert uavhengig. Manifest og kontrollfil beholdt innhold, inode og endringstid gjennom alle tre avlesinger. Ingen generell påstand om fysisk maskinvare eller gjenoppretting etter krasj.

[Før endring](open-readback.log) · [UI etter endring](changed.png) · [Uavhengig feildiagnose](changed-readback.log) · [Ny kontroll etter tilbakeføring](restored.png) · [Sluttavlesing](restored-readback.log) · [Installert pakke og binær](install.log).

OpenClaw viste 64 % ukekvote før start, over 10 % reserve. Rot hadde 4,5 GB ledig. Gjest 35269 er av uten ACPI, prøvelaget er fjernet og leasen ledig. De 42 originalleddene var skrivebeskyttet. Kjedemanifest, filidentiteter og gatewaystatus var uendret. Ingen backupoperasjon, restart, Syncthing eller publisering. [Startkontroll](pre-execution-nodes.log) · [Tilbakelevering](run.log).
