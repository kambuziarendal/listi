# A01: Én gyldig rad og én utdatert rad i samme prosjektkopiering

**Den gyldige raden ble kopiert.** I installert Listi 0.38.2-1, bygg 18caf18164e7, ga én **Confirm copy** kvitteringen «1 copied, 1 not confirmed copied in this plan». Den utdaterte raden sto først i forhåndsvisningen og stoppet ikke den neste. [Plan](preview.log) · [Kvittering med begge rader](receipt.png) · [Pakke og app](install.log).

I **View > Compare folders… > Review project copies…** foreslo Listi én ny `.incoming`-fil ved siden av hver eksisterende målfil. Etter forhåndsvisningen, før bekreftelsen, skrev en separat prosess nye byte bare til A-stale.txt på målet, uten å bytte inode. [Måling før bekreftelse](external-edit.log).

| Rad | Listis beslutning | Direkte avlesing av målet etterpå |
|---|---|---|
| A-stale.txt | [Skipped: original destination changed since comparison](stale-row.log) | Målfilen beholdt den sene redigeringen: `A late edit\x00\xfd\n`. Ingen A-stale.txt.incoming. |
| Z-valid.txt | [Copied: Z-valid.txt.incoming](valid-row.log) | Ny søskenfil med kildens eksakte 11 byte: `Z source\x00\xfe\n`. Den eksisterende målfilen beholdt `Z old target\n`. |

Byteverdiene er skrevet med escape-notasjon. En separat prosess listet begge mappene og åpnet alle filene etterpå. Den gyldige søskenfilen var eneste tillegg. Begge kilder og begge eksisterende målfiler beholdt byte, inode og endringstid fra rett før bekreftelsen. [Tilbakelesing med heksadesimale byte og SHA-256](files-after.log).

Tidligere installert prøve dekket en plan med bare gyldige rader og en med bare utdaterte eller opptatte rader, ikke denne kombinasjonen. Resultatet gjelder prosjektkopier ved siden av originalene, ikke overskriving.

**Tilbakelevering:** 57 % ukekvote og 4,3 GB ledig rotplass før start. Gjest 35269 av uten ACPI, prøvelag fjernet og lease ledig. De 42 originalleddene var skrivebeskyttet; kjedemanifest, filidentiteter og gatewaystatus var uendret. Backup urørt; ingen bygg eller publisering. [Startkontroll](pre-execution-nodes.log) · [Sluttkontroll](final-nodes.log) · [Kjørelogg](run.log).
