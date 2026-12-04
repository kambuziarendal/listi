# A27: Identifisere feilfilen i standardvinduet

**Reprodusert i installert 18caf18164e7 og rettet lokalt.** I originalen viste Files > Verify SHA-256 manifest filnavn og «1 of 2» i et vindu på ca. 215 piksler. Valg av første rad og horisontal rulling til høyre viste resultatene, men flyttet filnavnene ut av syne. Brukeren måtte følge samme rad mellom to visninger. [Ved åpning](baseline.png) · [Etter rulling](baseline-scroll2.png).

**Endring:** Den native kolonnetabellen fikk mindre bredde enn summen av fil- og resultatkolonnene selv om kolonnene hadde egne bredder. Nå ber verifiseringstabellen om en minste bredde for begge kolonnene samt marg og rullefelt. Bare SHA-256- og SFV-verifisering bruker den nye størrelsen. Detaljkolonnen kan fortsatt rulles frem, og kvitteringer og verifiseringslogikk er ikke endret. Lokal diff (lokalt bevis) · Kilde (lokalt bevis).

| Native prøve med rettingen, uten rulling eller endring av vindusstørrelse | Det som kunne leses samtidig |
|---|---|
| SHA-256, ett siffer endret i en 16-byte fil | contract.txt: Changed; control.txt: Match |
| Opprinnelig innhold tilbake, Check again i samme vindu | contract.txt: Match; control.txt: Match |
| SFV, annen rad feiler | control.txt: Match; missing.txt: Missing |

[Første feilrad](candidate-changed.png) · [Ny kontroll](candidate-restored.png) · [SFV med manglende fil](candidate-sfv.png) · [Uavhengig SHA-256 før tilbakeføring](changed-readback.log) · [Etter tilbakeføring](restored-readback.log).

**Verifikasjonsgrense:** Originalen ble prøvd fra den installerte appmenyen. Den eksakte tidligere byggkatalogen fantes ikke i gjesten, og en alternativ objektbuffer hadde mange avvikende kildefiler. For å unngå fullbygg ble selve rettede produksjonsvinduet og kontrollkoden kompilert og kjørt i en liten separat Haiku-app på samme skrivebord (1280 × 800). Testrammen leverte manifeststien, men ingen falske rader eller resultater. Lokal og gjestelest vinduskilde hadde identisk SHA-256. Ingen ny komplett HPKG er bygget, installert eller publisert. Testramme (lokalt bevis) · Byggkommando (lokalt bevis) · [Kilde- og binæridentitet](native-identities.log). Kun lokal arbeidskopi på base 18caf18164e7; git diff --check besto.

64 % ukekvote ved start. Eksisterende gjest 35269 er av uten ACPI, prøvelaget fjernet og leasen ledig. Alle 42 originalledd var skrivebeskyttet; kjedemanifest, filidentiteter og gatewaystatus var uendret. Ingen backupendring, restart eller Syncthing. [Startkontroll](pre-execution-nodes.log) · [Tilbakelevering](run.log).
