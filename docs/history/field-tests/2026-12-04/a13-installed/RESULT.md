# A13: Egen programhandling fra Files-menyen, også etter ny start

**Bestått i installert Listi 18caf18.** A13-matrisen hadde fra før bevis på separate argumenter via hey. Denne prøven opprettet i stedet en navngitt programhandling i installert Listi og verifiserte gjenbruk på et nytt utvalg ved å lese i selve mottakerprogrammet.

1. I **View > Workspace > Customize workspace… > Selection action** valgte vi **New action**, anga navnet «A13 Read in StyledEdit» og programmet /boot/system/apps/StyledEdit. Deretter **Keep in draft > Save**.
2. To filer med mellomrom i navnene ble valgt i First-mappen. **Files > A13 Read in StyledEdit** åpnet to separate dokumenter. En uavhengig avlesing av tekstfeltene i StyledEdit bekreftet hele innholdet på henholdsvis 20 og 21 byte, inkludert siste linjeskift. [Valgte stier](first.log) · [Mottakeravlesing og kontrollert avslutning av Listi](receiver-before.log).
3. En ny Listi-prosess åpnet Second-mappen. Samme menyhandling var tilgjengelig uten ny konfigurering. Med bare A13 later.txt valgt mottok StyledEdit den nye filen og viste «Reused after restart» med linjeskift, alle 21 byte. Uavhengig filavlesing viste uendret inode, endringstid og SHA-256 for alle tre originaler. [Tilbakelesing](receiver-after.log) · [Skjermbilde](reused.png).

Dette gjelder én lagret handling for lokale tekstfiler og et installert Haiku-program. Det er ikke bevis for makroer, shell-skript eller et plugin-API.

[Installert pakke og apphash](install.log). Ukekvote 67 % igjen ved start. 42 originalledd var skrivebeskyttet før CPU-start. Gjest 35269 er av etter QMP-avslutning uten ACPI; disponibelt lag fjernet og lease ledig. Kjedemanifest, filidentiteter og gatewayens PID/omstartsteller uendret. [Startkontroll](pre-execution-nodes.log) · [Tilbakelevering](run.log). Backup urørt. Ingen bygg eller publisering.
