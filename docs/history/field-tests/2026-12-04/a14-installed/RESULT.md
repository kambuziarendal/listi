# A14: Eldre versjon, festing og opprydding

**Delvis: En eldre versjon kunne velges og gjenopprettes. Den kunne ikke festes eller prøves etter historikkopprydding i installert Listi 18caf18.** Å velge et punkt på tidslinjen er ikke å beskytte det mot sletting. Det installerte historikkvinduet tilbyr ingen handling for festing, opprydding eller rotasjon. [Vinduet på eldste punkt](older.png). Dette stemmer med A14-matrisens åpne retensjonsbehov og produktguiden ved kandidatens revisjon. Tidligere bevis var den native folder-history-window-testen.

**Installert prøve:** I en ny BFS-mappe med draft.bin og en kontrollfil åpnet vi Files > Folder history…, valgte en egen tom historikkmappe og lagret første versjon. Etter å ha endret draft.bin lagret vi en ny versjon. Tidslinjen viste 2/2. Med forrige-pilen ble 1/2 valgt; vinduet viste «Read-only · Oldest saved version». [Avlest tidslinje](save.log). Vi brukte Restore folder… og Restore copy til en ny, separat mappe. Ingen manuell sletting av historikkfiler ble brukt som erstatning for en oppryddingsfunksjon.

**Uavhengig tilbakelesing:** Den gjenopprettede draft.bin hadde nøyaktig de gamle 12 bytene, mens dagens original fortsatt hadde de nye 12 bytene. De hadde ulike inoder og SHA-256. Den levende kontrollfilens inode, endringstid og SHA-256 var uendret fra før første lagring; den gjenopprettede kontrollkopien hadde identiske byte. [Rådata med byte og hasher](readback.log). Resultatet er **ikke** bevis på at et punkt overlever opprydding.

[Installert pakke og app](install.log). 67 % ukekvote gjensto ved start. Disponibelt skrivelag over 42 skrivebeskyttede originalledd. [Startkontroll](pre-execution-nodes.log) og [tilbakelevering](run.log). Ingen bygg eller publisering.
Etterkontroll: 35269 er av uten ACPI, prøvelaget er fjernet og leasen er ledig. Kjedemanifest, filidentiteter og gatewayens PID/omstartsteller er uendret.
