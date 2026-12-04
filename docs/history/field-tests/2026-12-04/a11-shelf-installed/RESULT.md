# A11: Lagret Shelf-samling etter ny programstart

**Bestått i installert Listi 18caf18.** To ulike filer het begge Note.txt. Fra hver sin mappe, A11-East og A11-West, ble de valgt og lagt til med Files > Add to Shelf. Listi > Show Shelf viste to separate rader, hver med riktig originalmappe og status Ready. [Før lagring](working.png).

Collections > Save current Shelf... lagret «A11 East and West». Deretter ble Listi avsluttet via Files > Quit Listi, og det ble kontrollert at prosessen var borte. [Lagring og avslutning](quit.log). En ny Listi-prosess startet med [tom arbeidshylle](empty.png). Etter Collections > Load > A11 East and West viste [den gjenåpnede samlingen](loaded.png) begge Note.txt-referansene med hver sin mappe og status Ready. Meldingen om å koble til eventuelle utilgjengelige referanser var generell; ingen av disse radene var utilgjengelig.

Uavhengig lesing av begge originalstier bekreftet samme enhet, inode, størrelse, endringstid og SHA-256 som før de ble lagt til. Filene hadde forskjellige byte og hash, og hver mappe inneholdt fortsatt bare sin egen Note.txt. [Tilbakelesing](load.log). Radene ble kontrollert på skjermen: riggens første forsøk på å telle Item via hey ble ikke støttet av denne listevisningen.

Tidligere bevis i A11-matrisen var den native shelf-collections-window-testen. Her ble den installerte appen brukt fra filmenyen gjennom en full programavslutning og innlasting. Ingen prøve av flyttede eller slettede originaler. [Pakke- og appidentitet](install.log).

Gjesten brukte disponibelt skrivelag over 42 skrivebeskyttede originalledd. 67 % ukekvote gjensto ved start. [Før CPU-start](pre-execution-nodes.log), [tilbakelevering](run.log). Ingen bygg eller publisering.
Etterkontroll: Gjesten er av uten ACPI, leasen er ledig og skrivelaget er fjernet. Kjedemanifest, filidentiteter og gatewayens PID/omstartsteller er uendret.
