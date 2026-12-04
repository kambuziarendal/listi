# A12: Gjennomgå duplikater og legg bare valgt kopi i papirkurven

**Bestått i installert Listi 18caf18 som en manuell flyt.** Duplikatrapporten er skrivebeskyttet; den har ikke en innebygd behold/fjern-handling. Tidligere A12-bevis i konkurransematrisen var den native duplicate-review-testen. Her brukte vi den installerte rapporten som beslutningsgrunnlag og kontrollerte utfallet av en separat, bekreftet filhandling.

1. Tre lokale filer i to undermapper var seks byte hver. Original og kopi hadde ulike navn og identiske byte; kontrollfilen avvek i siste byte. **View > Find duplicate files… > Same file size > Scan** samlet alle tre og opplyste at innhold ikke var sammenlignet.
2. **Same contents (SHA-256) > Scan** viste bare originalen og kopien i én verifisert gruppe. Kontrollfilen var ikke med. Alle tre hadde fortsatt samme inode og SHA-256 som før skanning. [Avlest tekst fra begge rapportene](scan.log) · [installert rapport](verified.png).
3. Fra filpanelet åpnet vi mappen Spare, kontrollerte at bare den gjennomgåtte A12-copy.bin var valgt, valgte **Files > Move to Trash** og bekreftet. En separat prosess fant kopien i /boot/trash på samme inode og med samme byte som før. Den gamle stien var borte. Originalen og den like store kontrollfilen lå fortsatt på sine opprinnelige stier med uendret identitet, størrelse og SHA-256. [Tilbakelesing av alle tre filene](cleanup.log).

Ingen permanent sletting, endring mellom gjennomgang og bekreftelse eller automatisk rydding ble prøvd. [Pakke- og apphash](install.log). Ukekvote 67 % igjen før start. Samme gjest med disponibelt skrivelag over 42 skrivebeskyttede originalledd. [Startkontroll](pre-execution-nodes.log) · [tilbakelevering](run.log). Ingen bygg eller publisering.
Etterkontroll: 35269 er av uten ACPI, prøvelaget er fjernet og leasen ledig. Originalkjeden, gatewayens PID og omstartsteller er uendret.
