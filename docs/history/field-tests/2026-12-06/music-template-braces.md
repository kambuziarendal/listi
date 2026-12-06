# Til White: bokstavelige krøllparenteser i musikkmalen

Bulk rename → Rename from tags → Template: før ble alle åpne krøllparenteser tolket som starten på et felt. Nå gir {{ og }} bokstavelige tegn. Hjelpeteksten viser syntaksen. Vanlige felt og kravet om minst ett faktisk metadatafelt er uendret. Dette er forhåndsvisning av nye navn; ingen endring i kopimotor eller Apply.

Privat patch mot c334fa61b0646d9e (Listi 0.38.2-1). git apply --check besto. SHA-256:
f568cf9a77ad5d3f144ce9f07a60e084a3eb320dd42e36a2479e329c1d509507  product.patch

Kjør python3 test.py og bash syntax.sh. Vertstesten kjører produktets MusicName på en prøvefil med tittel «Song» levert av metadataadapter. Før feilet {{{title}}}; etter ble forslaget {Song}.mp3. {{demo}} {title} ga {demo} Song.mp3. Vanlig tittelmal var uendret; bare bokstavelig tekst, en løs sluttparentes og ukjent felt ble fortsatt avvist. Begge endrede kilder besto syntakssjekk med Haiku-headere. Ikke testet: virkelig tagglesing, GUI eller omdøping på disk. Ingen gjest, push eller ekstern melding.

