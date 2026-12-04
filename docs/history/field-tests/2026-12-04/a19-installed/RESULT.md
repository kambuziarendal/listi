# A19: Forhåndsvis, forkast og lagre lokal tekst

**Bestått i installert Listi 18caf18.** Prøven brukte Quick view og den innebygde editoren, ikke StyledEdit. Den lokale BFS-filen hadde to tekstlinjer, UTF-8 med BOM, CRLF og et eget kontrollattributt. Tidligere matrisebevis gjaldt inspector-document og installert EPUB-sidebytte.

1. **View > Quick view** viste begge opprinnelige linjer. [Avlest forhåndsvisning](preview.log).
2. **Files > Edit:** Vi erstattet teksten med «discardme». Mens utkastet var åpent, inneholdt filen fortsatt originalbytene. Ved Esc åpnet Listi [dialogen for ulagrede endringer](discard.png). Vi valgte **Discard**. En separat prosess gjenåpnet filen og bekreftet alle 28 originalbyte, inode og BFS-attributt. Åpning i editoren på nytt viste den opprinnelige teksten.
3. I det nye utkastet skrev vi «saved», linjeskift og «text», og valgte **Command+S**. Uavhengig tilbakelesing viste nøyaktig 14 byte: UTF-8-markøren, «saved», CRLF og «text», uten et ekstra linjeskift. Inode 1624216 og attributtet A19:Marker med verdien retain-me var uendret. [Byte og SHA-256 før og etter](readback.log) · [lagret visning](saved.png).

Prøven gjelder en liten lokal, skrivbar tekstfil. Ingen test av store filer, andre kodinger eller samtidige endringer. [Installert pakke og apphash](install.log). 65 % ukekvote igjen før start. Ett disponibelt skrivelag over 42 skrivebeskyttede originalledd. [Startkontroll](pre-execution-nodes.log) · [Tilbakelevering](run.log). Ingen bygg eller publisering.
Etterkontroll: 35269 avslått uten ACPI, skrivelag fjernet, lease ledig. Originalkjede og gatewayens PID/omstartsteller uendret.
