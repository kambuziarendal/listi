# A16: Avbryt ny CLI mens en terminaljobb pågår

**Bestått i installert Listi 18caf18164e7, versjon 0.38.2-1.** Cancel lot den opprinnelige forgrunnsjobben fullføre i First. Det aktive filpanelet ble stående i Next.

1. Fra First åpnet vi **Listi > Terminal here > Active lister** og startet en liten forgrunnsjobb uten bakgrunnskjøring. Jobben skrev sin PID (542) til et relativt filnavn og ventet på et prøvesignal, med 40 sekunders øvre grense. En separat prosess bekreftet at PID 542 levde, og at sluttfilen ennå ikke fantes.
2. Vi navigerte det aktive panelet til Next og valgte **Active lister** igjen. Mens jobben fortsatt ventet, spurte Listi: «Close the current CLI and start a new shell in /boot/home/A16-active/Next? Any running command will stop.» Vi valgte **Cancel**, ikke «Start new CLI». Etter at spørsmålet var lukket, var samme PID fortsatt i live, uten sluttfil, og panelet viste Next.
3. Først da ga vi prøvesignalet. Jobben skrev det relative filnavnet completed.txt og avsluttet. En separat gjesteprosess åpnet filen igjen i First og bekreftet nøyaktig innhold: `A16 completed\n/boot/home/A16-active/First\n542\n` (her betyr \n linjeskift). Den bekreftet også at PID 542 var avsluttet, at Next var tom og at Listis aktive panel rapporterte Next som klar.

[Start og navigasjon](start.log) · [Bekreftelsesdialog](question.png) · [Etter Cancel](cancel.log) · [Uavhengig sluttavlesing](readback.log) · [Sluttbilde](completed.png) · [Prøvejobb](job.py).

Prøven gjelder avbrutt opprettelse av ny CLI mens én lokal forgrunnsjobb kjørte. Den verken avbrøt selve jobben eller bekreftet oppstart av nytt skall. [Pakke- og apphash](install.log).

**Tilbakelevering:** 61 % ukekvote ved start, 4,4 GB ledig rotplass. Eksisterende gjest 35269 avslått uten ACPI, lite engangslag fjernet og lease ledig. 42 skrivebeskyttede originalledd, uendret kjedemanifest, filidentiteter og gatewaystatus. Backup urørt. Ingen ny VM, restart, bygg, Syncthing eller publisering. [Startkontroll](pre-execution-nodes.log) · [Sluttkontroll](final-nodes.log) · [Tilbakelevering](run.log).
