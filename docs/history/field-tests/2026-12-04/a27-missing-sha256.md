# A27 – manglende fil i SHA-256-manifest

Installert Listi 0.38.2-1 (18caf18164e7): Verify SHA-256 manifest viste Missing for missing.txt og Match for control.txt. Filnavnene var synlige ved standardbredde; status krevde horisontal rulling. Oppsummeringen alene viste bare at én av to stemte.

Uavhengig sha256sum -c bekreftet at missing.txt manglet og at kontrollfilens 13 byte stemte. Manifestet var uendret. Gjest avsluttet uten ACPI, originalkjeden og backup bevart. Bevis lokalt: a27-manglende-fil/RESULT.md, filenames.png, status-rows.png og readback.log.
