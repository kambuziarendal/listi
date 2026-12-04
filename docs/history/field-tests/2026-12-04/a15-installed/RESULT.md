# A15: Åpne et lagret arbeidssett etter at en valgt fil er byttet ut

**Bestått i installert Listi 18caf18.** En ny Listi-prosess åpnet det eksplisitt lagrede arbeidssettet med riktig mappe i begge paneler. Utvalget ble gjenopprettet for den uendrede filen, men ikke for en ny fil med samme navn som den gamle. Det allerede åpne vinduet ble stående.

Tidligere A15-bevis var working-windows i den native testsuiten og flere installerte filvinduer. Her ble arbeidssettet lagret og åpnet fra Window-menyen med en faktisk filutskifting mellom to Listi-prosesser:

1. Venstre panel viste Left og høyre Right. A-stable.txt og B-replaced.txt var valgt. **Window > Save working set… > Save selected windows** lagret «A15 restore selection». Listi ble helt avsluttet. [Opprinnelig utvalg og prosesskontroll](save.log).
2. Den gamle B-replaced.txt ble flyttet ut av panelet og bevart. En ny fil med andre byte og annen inode ble opprettet på den gamle stien. En ny Listi-prosess åpnet bare Observer-vinduet.
3. **Window > Open working set…** viste begge de lagrede mappene og ett nytt vindu [før bekreftelse](chosen.png). Etter **Open windows** ble begge panelstiene, begge åpne vinduer og hele kildeutvalget lest fra den installerte appen. Bare A-stable.txt var valgt. En separat filavlesing verifiserte innhold, inode og SHA-256 for den stabile filen, den bevarte gamle filen og erstatningen. [Råavlesing](readback.log) · [skjermbilde etter åpning](result.png).

Dette beviser brukerinitiert lagring og gjenåpning, ikke automatisk gjenoppretting av siste økt. Ingen filjobb ble bestilt.

[Installert pakke og apphash](install.log). 66 % ukekvote igjen ved start. Disponibelt skrivelag over 42 skrivebeskyttede originalledd. [Startkontroll](pre-execution-nodes.log) · [tilbakelevering](run.log). Ingen bygg eller publisering.
Etterkontroll: 35269 avslått uten ACPI, prøvelaget fjernet og leasen ledig. Kjedemanifest, filidentiteter og gatewayens PID/omstartsteller uendret.
