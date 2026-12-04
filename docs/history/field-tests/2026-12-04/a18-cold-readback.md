# A18: BFS-kontroll etter andre nedstengningspanikk

**Bestått ved remontering fra det verifiserte sluttbildet.** Haikus `checkfs -c /boot` undersøkte **244 866 noder**: **0 ikke-allokerte blokker, 0 dobbeltmarkerte og 0 frigjørbare**. Ingen nye feilmeldinger; exit 0. Dette er en måling av BFS etter montering i den samme gjesten, ikke en frakoblet BFS-måling av de rå originalbytene. Den viser ikke at årsaken til nedstengningspanikken er rettet.

## Hva som ble målt

Den eksklusive kontrollen brukte samme Haiku 35269 og samme 42-ledds disk som etter den andre panikken, ikke sikkerhetskopien fra før reparasjonen. En identisk kjedebeskrivelse ble kontrollert mot den tidligere tilbakeleveringen. Ingen egnet frakoblet Haiku BFS-kontroll ble funnet på verten. Et tomt midlertidig qcow2-lag refererte derfor til sluttbildet. Original gjestegeometri, CPU, minne, nettverk og kjerne ble beholdt.

Før gjestens første instruksjon var CPU-en stoppet. For hvert av de 42 originalleddene viste QMP både qcow2-formatnoden og den underliggende filnoden som skrivebeskyttet; bare kontrollvisningen var skrivbar. Etter oppstart bekreftet Linux-fildeskriptorene uavhengig at samtlige 42 originaler kun var åpnet for lesing. Haiku identifiserte `/boot` som BFS-enhet 3, volum `anyvm.org`, på `/dev/disk/ata/0/master/raw`. Det ble kjørt én `checkfs -c` og ingen reparasjon. Alle skriveeffekter av oppstart og montering tilhørte kontrollvisningen.

## Identitet og tilbakelevering

Alle 42 filene ble lest i sin helhet før og etter. SHA-256, enhet, inode, lengde, mtime og ctime var identiske for hvert ledd. Sluttbildets topplag hadde SHA-256 `6a86f5c00d9e431314074c4e329bea81d6ab7be7d2b2effcbbad000cdcfe9be3` begge ganger. De to identitetsmanifestene er byteidentiske. Det ble ikke gjort en stor kloning.

Etter kontrollen ble gjesten stoppet via QMP uten ACPI-forsøk. Det midlertidige laget brukte 900 KiB allokert på /tmp og er fjernet. Lytteren på port 35269 er borte, leasen er ledig og gatewayens PID og omstartsteller er uendret. Den bevarte sikkerhetskopien og forrige RESULT.md ble ikke endret. Ingen installasjon, ny A18-prøve, nettverksendring eller kjerneendring.

