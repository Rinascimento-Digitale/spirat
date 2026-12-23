# EU Commercialization & Compliance Checklist

Before selling finished Spirat boards in the EU:

## 1. CE Marking (Hardware & Radio)
- **RED (2014/53/EU)**: Radio compliance. Using the pre-certified `ESP32-C6-MINI-1-N4` module covers intentional 2.4 GHz Wi-Fi radiator parameters when following Espressif's antenna keep-out layout.
- **Wi-Fi Only (Zero Bluetooth / BLE)**:
  - Keep Bluetooth/BLE **completely disabled in firmware** (`btStop()`, zero BLE stack compiled/used) and **never mention Bluetooth/BLE** in marketing, docs, or packaging.
  - Why: Since March 2026, Bluetooth SIG charges **$12,000 USD per product qualification** (even on the $0/year Adopter tier). Onboarding via **standard Wi-Fi QR code (`WIFI:T:WPA;S:...;P:...;;`) + Captive Portal** gives a 1-scan smartphone UX with **$0 Bluetooth SIG fees**.
- **EMC (EN 301 489-1 / -17)**: Radiated & conducted emissions and immunity testing on the finished universal board + cable in an accredited lab (~2,000–5,000 € one-time).
- **RoHS (2011/65/EU)** & **GPSR (EU 2023/988)**: Lead-free PCBA, RoHS BOM declarations, technical risk file, safety manual in target languages, batch/serial traceability.

## 2. RED Cybersecurity (EN 18031-1, active Aug 2025) & EU Cyber Resilience Act (CRA, Reg. EU 2024/2847)
Connected radio products placed on the EU market must ALREADY satisfy **RED Art. 3(3)(d/e/f) / EN 18031-1** (mandatory since August 2025), and **CRA** adds full lifecycle obligations (vulnerability reporting Sept 2026, full enforcement Dec 2027):
- **Hardware Secure Boot & Flash Encryption**:
  - Enable **ESP32-C6 Secure Boot v2 (RSA-3072 or ECDSA-P256)** + **Flash Encryption (AES-XTS)** in hardware eFuses on commercial CE units, and verify cryptographic signatures on all OTA updates.
  - **Flash Layout Rule (plan from v1!)**: Reserve **64 KB** for the signed 2nd-stage bootloader (place `partition-table.csv` at offset **`0x10000`** instead of `0x8000` in production ESP-IDF builds, because partition table offsets cannot be moved over OTA later).
- **No Universal Default Passwords**:
  - Provision every board at factory flash time with a **unique per-device SoftAP WPA2 key** and **unique Cloud claim token** stored in NVS/flash and printed on the unit's QR label.
- **SBOM & Vulnerability Policy**:
  - Generate an automated CycloneDX/SPDX SBOM per firmware release, publish a `SECURITY.md` disclosure contact, and provide signed security OTA updates for the declared support period (minimum 5 years under CRA).
- **Reconciling CRA with Open Hardware**:
  - **Consumer CE Edition**: Ships with Secure Boot v2 enabled and signed firmware for non-technical end users.
  - **Unfused Maker / Dev Kit Edition**: Sold explicitly as an evaluation/development module with unfused eFuses so Home Assistant tinkerers can flash custom ESPHome builds (or burn their own Secure Boot key).

## 3. WEEE / RAEE, Trademarks & GDPR
- **WEEE / RAEE**: Register in the national producer registry (Italy: Registro AEE) and print the crossed-out wheeled bin symbol.
- **Trademarks**: Use HVAC brand names strictly descriptively ("Compatible with Mitsubishi Electric CN105"); state clearly that third-party installation may affect OEM warranty.
- **GDPR (Spirat Cloud)**: Host EU user data in the EU, publish Privacy Policy & ToS, and provide self-service account/device deletion.
