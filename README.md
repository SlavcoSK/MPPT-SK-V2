# MPPT-SK-V2 – solárny MPPT regulátor nabíjania na ESP32

Jednotný firmvér pre hardvér PROJECT FUGU (synchrónny buck, ESP32, ADS1015/1115, ACS712-30A).
Nahrádza verzie [MPPT-regulacia-ESP32](https://github.com/SlavcoSK/MPPT-regulacia-ESP32) (V1.12)
a [MPPT-Regulacia-ESP32-V1.2](https://github.com/SlavcoSK/MPPT-Regulacia-ESP32-V1.2).

- batérie: olovené, AGM, GEL, **LiFePO4**; systém 12 V / 24 V (aj automaticky)
- nabíjanie BULK → ABSORPCIA → FLOAT, koniec absorpcie podľa prúdu alebo času
- MPPT (P&O s priemerovaním) + prúdový a napäťový limit, predikčná PWM proti spätnému prúdu
- ochrany (prepätie, nadprúd, teplota, ADC, teplomer), nočný úsporný režim
- LCD 16x2 menu a WiFi webová stránka po slovensky

**Stav:** verzia 2.0 (2026-12-29) – skompilovaná (esp32 core 3.3.10) a overená simuláciou na PC
(`test/`), na skutočnej DPS zatiaľ netestovaná. Prvé spustenie len s laboratórnym zdrojom s obmedzeným prúdom.

Návod: [MPPT_SK_V2/NAVOD.md](MPPT_SK_V2/NAVOD.md)

Vychádza z [PROJECT FUGU](https://github.com/AngeloCasi/FUGU-ARDUINO-MPPT-FIRMWARE) (Angelo Casimiro, CC0).
