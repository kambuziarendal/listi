# A08: Avbryte en SFTP-opplasting ved navnekollisjon

**Ja.** I installert Listi 0.38.2-1 (QA-bygg 18caf18164e7) stoppet **Files > Copy Left → Right** ved eksisterende `source/note.txt`. Brukeren kunne velge **Abort** og beholde både det lokale utkastet og serveroriginalen på hver sin opprinnelige sti.

Den lokale prøvefilen ble forberedt ved å endre «First» til «Second». I motsetning til [forrige A08](../a08-remote-edit/RESULT.md) var målet den allerede eksisterende filen med samme navn, ikke en tom målmappe. Vi brukte installert Listi mot en disponibel SFTP-server på loopback med festet vertsnøkkel. [Pakkehash](install.log) · [Paneler før opplasting](prepared.png) · [Manuell kopikommando](upload.log).

**Beslutningen:** Listi viste «note.txt already exists. What should Listi do?», hele målstien og «Waiting for decision · 0%». Køen tilbød **Skip** og **Abort**. Vi klikket **Abort**. Køen ble tom og oppsummeringen sa «Copy cancelled: 0 completed, 0 skipped». Filraden fikk samtidig rød **Failed**-status. [Før klikket](attempted.png) · [Etter klikket](aborted.png).

| Uavhengig avlesing | Før og etter Abort |
|---|---|
| Lokal working/note.txt | 17 byte: `Second revision.` fulgt av LF. Samme SHA-256 før og etter. |
| SFTP source/note.txt | 16 byte: `First revision.` fulgt av LF. Samme SHA-256 før forsøket, mens spørsmålet sto åpent og etter avbrudd. |
| Serverens control.bin | Samme 10 byte, inkludert nullbyte og FF. Ingen ekstra eller delvis opplastet fil i prøvetreet etterpå. |

Lokale byte ble lest fra en separat gjesteprosess, serverens filer direkte fra verten. [Lokalt før](local-before.log) · [Lokalt etter](local-after.log) · [Server før](remote-before.log) · [Server under beslutning](remote-pending.log) · [Server etter](remote-after.log). Dette viser avbrudd ved navnekollisjon før overføring, ikke avbrudd midt i en pågående overskriving.

**Tilbakelevering:** 59 % ukekvote og 4,3 GB ledig rotplass ved start. Gjest 35269 er av uten ACPI, prøvelaget fjernet og leasen ledig. De 42 originalleddene var skrivebeskyttet; kjedemanifest, filidentiteter og gatewaystatus var uendret. Prøveserveren og videresendingen er avsluttet. Backup urørt; ingen bygg eller publisering. [Startkontroll](pre-execution-nodes.log) · [Sluttkontroll](final-nodes.log) · [Kjørelogg](run.log).
