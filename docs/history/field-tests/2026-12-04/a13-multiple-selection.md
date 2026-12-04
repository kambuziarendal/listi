# A13: Lagret handling med et ikke-sammenhengende utvalg

**Bestått i installert Listi 18caf18164e7 (0.38.2-1).** Én kjøring av den lagrede Files-handlingen ga én B_REFS_RECEIVED-melding i mottakerprogrammet, med nøyaktig to separate filreferanser: A chosen file.txt og C chosen file.txt, i visningsrekkefølge. B unselected file.txt lå mellom dem i samme panel og ble ikke sendt.

I motsetning til forrige A13-prøve var ikke alle filene i den aktive mappen valgt. Vi avleste mottakerens native referansemelding direkte, ikke bare hvilke dokumentvinduer programmet åpnet.

1. Lagret «A13 Record selected refs» under View > Workspace > Customize workspace… > Selection action. Avsluttet Listi helt og åpnet mappen i en ny prosess (502 til 620). Ingen handling ble kjørt på en enkeltfil.
2. Valgte første og tredje rad. Første forsøk på å utvide utvalget lot bare C stå valgt, så handlingen ble ikke startet. Med Ctrl-klikk bekreftet Listis SourceSelection deretter akkurat A og C. Skjermbilde · Aktuelt utvalg.
3. Kjørte Files > A13 Record selected refs én gang. Mottakerens råkvittering viser ett meldingssett i prosess 741 og begge fullstendige stier, uten duplikater eller kontrollfil. Den lille native testmottakeren registrerte hver refs-oppføring uten filtrering. Listi ble ikke bygget eller endret.
4. En separat prosess leste kvitteringen og alle tre originalfilene på nytt. Innholdet stemte byte for byte, inkludert nullbyte og ikke-UTF-8-byte. Inoder, endringstider og SHA-256 var uendret. Kjøring · Uavhengig kontroll.

Prøven gjelder lokale filer og én lagret programhandling, ikke skallargumenter eller flere mottakerprogrammer. Installert pakke og apphash.

**Tilbakelevering:** 60 % ukekvote ved start, 4,3 GB ledig rotplass. Gjest 35269 av uten ACPI, prøvelaget fjernet og leasen ledig. Alle 42 originalledd var skrivebeskyttet. Kjedemanifest, filidentiteter og gatewayens PID/omstartsteller var uendret. Backup urørt. Ingen ny VM, restart, Syncthing eller publisering. Startkontroll · Sluttkontroll · Tilbakelevering.

Råkvittering:

```
team 741
/boot/home/A13-flervalg/A chosen file.txt
/boot/home/A13-flervalg/C chosen file.txt
end
```
