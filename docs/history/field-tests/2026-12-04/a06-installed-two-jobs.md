# A06: To lokale kopijobber til samme BFS-volum

**Bestått i installert Listi 18caf18.** To forskjellige Listi-vinduer startet hver sin ordinære **Files > Copy Left → Right** én gang. Målmappene var forskjellige, men begge lå på BFS-enhet 3. Hver jobb hadde én mappe med en unik 14-bytes fil og én fil med opptatt målnavn. En tredje brukerflate, Observer, åpnet **Listi > Jobs in all windows…**.

1. Mens første jobb ventet på svar om det opptatte navnet, viste oversikten **Waiting for decision** for Batch-1 i Owner-1 og **Queued** for Batch-2 i Owner-2. Batch-1 var kommet fram. Målmappe 2 inneholdt fortsatt bare sine to eksisterende filer; Batch-2 var ikke opprettet. Skjermbilde av begge jobbene, uavhengig mappeavlesing.
2. Etter **Skip** i Owner-1 forsvant første rad. Batch-2 ble opprettet, og oversikten viste bare **Waiting for decision** for Batch-2 i Owner-2. Dette var en overgang fra volumkø til faktisk utføring, ikke bare en endring i sorteringen av radene. Skjermbilde, mapper etter frigivelse.
3. Etter **Skip** i Owner-2 var oversikten tom. En separat prosess åpnet begge kilder og mål: alle 14 byte i hver målfil stemte med sin egen fasit, inkludert nullbyte og 0xFF. Begge opptatte mål og begge kontrollfiler beholdt sitt opprinnelige innhold. Sluttavlesing med SHA-256, tom oversikt.

Første testassert antok feilaktig at Skip-kontrollens Enabled-verdi alltid er falsk for en køet jobb. Kontrollen kunne rapportere sann også når jobben var køet. Ingen beslutning ble sendt til jobb 2 da. Prøven fortsatte på de samme to jobbene; venting ble bekreftet med den synlige statusen, målmappeavlesingen og overgangen etter svar på jobb 1. Dette tester ikke prioritering blant tre eller flere ventende jobber, eller samtidighet på ulike volumer.

**Miljø:** Gjenbruk av HPKG fra 18caf18164e7db5f2f7523fa4b6f18b18547febc, pakke-SHA-256 c5932bc316f2c3b0c8e1335341ec084dbb9a4bdda60d925dfbe745f9a8c84cca, app-SHA-256 762259a18da26aba90b32f6dcf39b687e438de38f213ada2bf879a27cb866d79. Installasjon. Ingen bygg eller publisering.

**Tilbakelevering:** Alle 42 originalledd var åpnet kun for lesing før CPU-start, med uavhengig bekreftelse fra vertens fildeskriptorer. Skriving gikk kun til prøvelaget. Etter QMP-avslutning uten ACPI var 35269 av, laget fjernet og låsen ledig. Kjedebeskrivelse og filenes stat-identiteter stemte før og etter, uten ny stor hashlesing. Backupen var urørt. Gatewayens PID og omstartsteller var uendret. Kjøring, tilbakelevering.

bash: warning: setlocale: LC_ALL: cannot change locale (C.UTF-8)
Independent reopen /boot/home/two-jobs-qualification/Dest-1/Batch-1/test.bin 14 717565756520746573740001ff0a 032396ba191c3bd2e10975db5a0bda5e395624d444983a8fc06be0b9ab0f49fb
Independent reopen /boot/home/two-jobs-qualification/Dest-2/Batch-2/test.bin 14 717565756520746573740002ff0a 164d841dec39277ffdeee0028bddf13fa7eca35d099cfb86f622fd6d308ccae9
PASS exact payloads and preserved occupied/unrelated files in both directories.
