# EU Commercialization & Compliance Checklist

Before selling finished Spirat boards in the EU:

1. **CE Marking**
   - **RED (2014/53/EU)**: Radio compliance. Using the pre-certified `ESP32-C6-MINI-1-N8` module covers RF intentional radiator parameters, provided antenna layout follows Espressif reference design.
   - **EMC (EN 301 489-1 / -17)**: Radiated & conducted emissions and immunity testing on the finished board + cable in an accredited lab (~2,000–5,000 € one-time for the universal PCB).
   - **RoHS (2011/65/EU)**: Lead-free PCBA and compliant components (obtain RoHS declarations from supplier/JLCPCB).
   - **GPSR (EU 2023/988)**: Technical file, risk analysis, safety manual in target languages, batch/serial traceability on label.
   - **LVD**: Not triggered for <50V AC / <75V DC supply, though electrical safety around installation inside an AC unit must be addressed in the risk assessment and manual.
2. **WEEE / RAEE**
   - Register in the national WEEE producer registry (in Italy: Registro AEE) and include the crossed-out wheeled bin symbol on packaging/label.
3. **Trademark & Interoperability**
   - Use brand names strictly descriptively ("Compatible with Mitsubishi Electric CN105").
   - Include a clear notice that opening an AC unit or installing third-party hardware may affect the OEM warranty.
4. **GDPR (Spirat Cloud)**
   - Host EU user data in the EU, publish Privacy Policy & ToS, support account & device deletion.
