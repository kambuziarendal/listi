# A17: Egen snarvei for Rename

**Bestått i lokal Haiku-kandidat.** I Listi > Settings… > Workflow kan brukeren velge en ny kombinasjon under **Rename shortcut** og lagre. Valget erstatter den gamle snarveien på den vanlige Files > Rename-handlingen. Det er ikke en generell snarveieditor: valget gjelder bare Rename og tilbyr sju alternative Command+Shift-kombinasjoner med bokstavene R, M, G, H, J, U og W. Ingen funksjonstaster er lagt til eller brukt. Velgeren · Lokal patch med veiledning og regresjonstest.

| Normal flyt | Faktisk avlesing |
|---|---|
| Åpnet med eldre innstillinger, uten feltet for snarveien | Command+R åpnet Rename for Chosen.txt. Innstillingsfil før start, dialog. |
| Valgte Command+Shift+M i Workflow, lagret, avsluttet hele appen og startet en ny prosess | En separat prosess leste verdien 2 fra innstillingsfilen. I den nye appen åpnet Command+Shift+M dialogen «Rename: /boot/home/A17-binding/Chosen.txt». Command+R åpnet ikke dialogen. Lagret valg, ny appstart, dialog, kontroll av gammel snarvei. |
| Valgte Command+Shift+G | Med Control.txt valgt åpnet dialogen for Control.txt, ikke Chosen.txt. Da et tekstfilter hadde fokus, åpnet ikke kombinasjonen omdøping. Dialog, tekstfokus. |
| Valgte standarden igjen og startet appen på nytt | Command+R åpnet dialogen for Control.txt. Den tidligere egendefinerte kombinasjonen gjorde det ikke. Tilbakestilt verdi, standard, tidligere binding. |

Begge prøvefilene ble lest tilbake og var uendret. Vi avbrøt omdøpingsdialogene uten å endre navn. Eksisterende preferansetest med nye kontroller for standard, deling, gjenåpning og ugyldig lagret indeks: **87 kontroller, 0 feil**. Tilbakelesing og testutskrift.

**Byggstatus:** Base 18caf18164e7db5f2f7523fa4b6f18b18547febc, endelig kilde-ID 42847f5ec89e8900. Native, avgrenset bygg: App, MainWindow, Preferences og WindowKeyFilter ble kompilert i Haiku og lenket mot uendrede deler av installert Listi. SHA-256 for sluttkandidaten: b00b39ed999863900678feaaf9475df66e20a5e424281fdb733624e9b7f1af7e. Installert base, bygg, sluttbygg, verifiserte kildefiler. Den første GUI-runden brukte mellomkandidaten; sluttkandidaten ble prøvd etter at tekstfeltvernet ble avgrenset til nøyaktig valgt modifikatorkombinasjon. Ingen fullbygg, HPKG eller publisering.

Alle sju alternative kombinasjoner ble også brukt fra fillisten. I tillegg til M og G åpnet R, H, J, U og W dialogen for valgt fil. Ny appstart er særskilt kontrollert for M, G og standarden, ikke for hver enkelt bokstav.

**Tilbakelevering:** 61 % ukekvote ved start, 4,4 GB ledig rotplass. Gjest 35269 av uten ACPI, prøvelaget fjernet, leasen ledig. De 42 originalleddene var skrivebeskyttet. Kjedemanifest, filidentiteter og gatewayens PID/omstartsteller var uendret. Backup urørt, ingen restart eller Syncthing. Startkontroll · Sluttkontroll · Tilbakelevering.
