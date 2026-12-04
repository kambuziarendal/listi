# A19 – ekstern endring før lagring

Installert Listi 18caf18164e7 avviste lagring da en annen prosess hadde skrevet other002 til samme inode med uendret lengde. Etter kvittering viste editoren local003, separat disklesing other002. Ingen prøve av samtidig skriving under lagring. Bevis: a19-ekstern-endring/RESULT.md, after-ok.log og save-attempt.png i lokal prøvejournal.
