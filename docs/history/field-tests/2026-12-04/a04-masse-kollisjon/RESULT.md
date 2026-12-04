# A04: Masseomdøping med én opptatt og én ledig målsti

**Allerede målt i installert Listi på Haiku:** Én opptatt målsti blokkerte **Apply rename** for hele utvalget. Den ledige raden ble ikke omdøpt alene, og ingen fil ble overskrevet. Ingen ny gjestekjøring.

**Forhåndsvisning og faktisk valg:** Brukerflyten åpnet **Files > Bulk rename...** med nøyaktig `raw-C.txt` og `raw-D.txt` valgt. Etter at utvalget var låst, opprettet prøven en uvalgt fil på det ene målnavnet. Brukerhandlingen var **Load recipe**, med prefikset `sorted-` og erstatningen `raw` → `ready`. Listi genererte en ny forhåndsvisning: statusen inneholdt «blocked rows», og **Apply rename** var deaktivert. Det ble ikke valgt overskriving, og Apply ble ikke utført mens kollisjonen besto.

| Navn i prøvemappen | Tilstand etter forhåndsvisningen |
|---|---|
| raw-C.txt | Fortsatt til stede, 6 byte: `new C` etterfulgt av nullbyte |
| raw-D.txt | Fortsatt til stede, 5 byte: `new D` |
| sorted-ready-C.txt | Opptatt mål, fremdeles 21 byte: `someone else's target` |
| sorted-ready-D.txt | Ledig mål, ikke opprettet |

Testdriveren listet hele mappen og leste navn, inoder og alle byte direkte fra filsystemet både før og etter forhåndsvisningen. Resultatene var identiske. Først **etter** denne kontrollen fjernet prøven kollisjonsfilen; den senere vellykkede Apply-kjøringen er ikke bevis for omdøping under kollisjon.

**Bevisgrunnlag:** [Utdrag fra installert kjøring](installert-utdrag.log), [testdriver på verifisert produktcommit](driver-utdrag.txt), [opprinnelig rapport](../a04-recipe-installed/RESULT.md). Produktcommit var `00355513cab64e777579d97ff36e95fb981f6cf9`; app- og pakkehash er med i råloggen. Dette er ikke en ny verifikasjon av den senere kandidaten `18caf18`.

**Ressurser:** 58 % ukekvote og 4,3 GB ledig rotplass ved avstemming. Ingen lease tatt, ingen gjest eller prøvelag startet, og ingen tilgang til originalkjeden eller backupen var nødvendig. Ingen bygg, restart, Syncthing eller publisering.
