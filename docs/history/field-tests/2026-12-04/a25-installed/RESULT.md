# A25: Fra Listi-favoritt til riktig dokument i StyledEdit

**Bestått i installert Listi 18caf18.** A25-raden viste allerede Tracker-åpning. Denne prøven gjaldt i stedet deling av et sted fra Listi til et annet programs native åpnepanel.

**Fasit:** To mapper inneholdt hver sin marker.txt. Målmappen «A25 Field Notes» inneholdt «A25 TARGET: 6419», kontrollmappen inneholdt «A25 CONTROL: 2843». To favoritter fantes før prøven. Målet var å åpne målfilen fra StyledEdit uten å skrive stien, mens kontrollfilen med samme navn allerede var åpen.

**Faktisk flyt:** Vi åpnet målmappen i Listi, valgte «Add to Haiku file panel favorites…» og bekreftet standardnavnet. Fra StyledEdits Open-panel åpnet vi Favorites. Favoritten og undermenyen med marker.txt var synlige. Det første klikket lukket menyen uten bekreftet mappebytte. Vi åpnet menyen igjen og valgte mappeoppføringen; panelet viste deretter «A25 Field Notes» og én fil. Etter valg av marker.txt og Open viste StyledEdit målteksten 6419, ikke kontrollteksten 2843.

**Uavhengig tilbakelesing:** En separat prosess fant nøyaktig én ny lenke under Tracker/Go. Den pekte til målmappens sti og samme inode (2163129). Begge tidligere favorittoppføringer beholdt inode og lenkemål. Begge markørtekster var uendret etter åpning. Prøven dekker StyledEdits åpnepanel, ikke alle programmer, lagrepaneler eller avinstallasjon.

[Kontrollfilen åpen](editor.png) · [Favoritt i StyledEdit](submenu.png) · [Riktig mappe i åpnepanelet](after-choice.png) · [Åpnet dokument](target-editor.png) · [Førtilstand og lenkekontroll](favorite.log) · [Sluttavlesing](final-readback.log) · [Installert pakke og binær](install.log).

OpenClaw viste 64 % ukekvote før start, over reserven på 10 %. Gjest 35269 er av uten ACPI, prøvelaget fjernet og leasen ledig. Alle 42 originalledd var skrivebeskyttet, med uendret kjedemanifest og filidentiteter etterpå. Gatewaystatus uendret. Ingen backupoperasjon, restart, Syncthing eller publisering. [Startkontroll](pre-execution-nodes.log) · [Tilbakelevering](run.log).
