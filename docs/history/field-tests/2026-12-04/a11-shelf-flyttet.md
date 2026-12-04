# A11: Åpne Shelf-referanser etter ekstern flytting

**Delvis i installert Listi 18caf18164e7 (0.38.2-1).** Direkte åpning fra radene i Shelf-vinduet fungerte ikke for noen av filene. Dobbeltklikk og Enter markerte raden, men viste ikke noe dokument eller noen åpningsfeil. Actions-menyen hadde «Copy all...», «Move all...», «Create archive...» og «Clear Shelf», ikke «Open». Kontrollreferansen var fortsatt brukbar til kopiering.

Begge tekstfilene ble lagt på samme Shelf med Files > Add to Shelf. Begge radene viste først Source og Ready. En separat prosess flyttet A11 moves.txt fra Source til Destination på samme BFS-volum, uten å endre navn, inode eller byte. A11 stays.txt ble liggende. Før flytting (lokalt bevis: original.png) · Uavhengig flytteavlesing (lokalt bevis: move.log).

| Forsøk i Shelf-vinduet | Resultat |
|---|---|
| Flyttet fil, dobbeltklikk og Enter | Fortsatt gammel Source-sti og **Unavailable**. Ingen dokumentåpning. |
| Urørt fil, dobbeltklikk og Enter | Fortsatt Source og **Ready**. Heller ikke her åpnet et dokument. |
| Actions > Copy all… før manuell reparasjon | Ingen målvelger. Listi meldte: «Relink or remove the missing or replaced reference (including ambiguous identity): /boot/home/A11-move/Source/A11 moves.txt». Dette var kopieringsfeilen, ikke et varsel fra dobbeltklikk. |
| Relink… for bare den utilgjengelige raden, deretter Copy all… | Bekreftelsen viste gammel og ny sti. Den flyttede referansen fikk Destination som mål; den andre beholdt Source. Begge filene ble kopiert til prøvemappen. |

Flyttet rad (lokalt bevis: open-moved.png) · Urørt rad (lokalt bevis: open-stable.png) · Menyer og vinduer (lokalt bevis: open-stable.log) · Kopieringsfeil (lokalt bevis: copy-attempt.log) · Relink-bekreftelse (lokalt bevis: confirm.png) · Reparert Shelf (lokalt bevis: relinked.png).

Refresh ble prøvd med mus etter at skriptet ikke kunne adressere knappen ved navn. Det ble ikke observert automatisk gjenfinning i denne kjøringen; dette fastslår ikke at flyttinger generelt aldri kan løses automatisk. Vi verifiserte kopiene fra filsystemet, ikke bare «Copy submitted»: nøyaktig to filer i målet, med egne inoder, henholdsvis 19 og 20 byte og riktig SHA-256. Den flyttede originalen lå bare på ny sti og den urørte på opprinnelig sti. Begge beholdt opprinnelig inode, endringstid og byte. Råavlesing (lokalt bevis: readback.log). Ingen samling ble lagret eller lastet.

**Tilbakelevering:** 59 % ukekvote ved start, 4,3 GB ledig rotplass. Gjest 35269 av uten ACPI, lite prøvelag fjernet og lease ledig. 42 skrivebeskyttede originalledd, uendret kjedemanifest, filidentiteter og gatewaystatus. Ingen backupendring, ny VM, restart, bygg, Syncthing eller publisering. Pakkehash (lokalt bevis: install.log) · Start (lokalt bevis: pre-execution-nodes.log) · Slutt (lokalt bevis: final-nodes.log) · Tilbakelevering (lokalt bevis: run.log).

### Tilbakelesing

```
bash: warning: setlocale: LC_ALL: cannot change locale (C.UTF-8)
PASS copy delivered
/boot/home/A11-move/Destination/A11 moves.txt b'A11 ORIGINAL MOVED\n' [3, 5722925, 19, 1796389396432013312, 'c7bcc1e5e12ee1c525ea707b6db6b77823a51349c022358af2d82b81155f1336'] delivered: /boot/home/000-A11-Copies/A11 moves.txt [3, 1624224, 19, 1796389396432013312, 'c7bcc1e5e12ee1c525ea707b6db6b77823a51349c022358af2d82b81155f1336']
/boot/home/A11-move/Source/A11 stays.txt b'A11 ORIGINAL STABLE\n' [3, 5722936, 20, 1796389396436207616, 'b27a6f2a8d070d6505ad2e44c9019fec662d5a42a6cf6cde9e6e8615c0db271d'] delivered: /boot/home/000-A11-Copies/A11 stays.txt [3, 1624225, 20, 1796389396436207616, 'b27a6f2a8d070d6505ad2e44c9019fec662d5a42a6cf6cde9e6e8615c0db271d']
Listi windows: ['Source · Listi', 'Listi: Shelf']
Shelf status: Copy submitted. See Operations for progress.
StyledEdit: 
Actions ['Copy all...', 'Move all...', 'Create archive...', '', 'Clear Shelf']
Collections ['Save current Shelf...', '', 'Load', 'Delete']
```
