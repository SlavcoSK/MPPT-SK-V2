# MPPT_SK_V2 – návod (verzia 2.0, 2026-12-29)

Jeden vlastný firmvér pre Slavkovu DPS (hardvér PROJECT FUGU). Nahrádza V1.12 aj V1.2.
Nabíja olovené (mokré), AGM, GEL a LiFePO4 batérie, 12 V aj 24 V.

## 1. Súbory

| Súbor | Čo obsahuje |
|---|---|
| `MPPT_SK_V2.ino` | piny, kalibrácia, WiFi heslo, setup/loop |
| `logika.h` | profily batérií, nastavenia, fázy nabíjania, MPPT – rovnaký kód testuje simulácia |
| `2_Senzory.ino` | ADS1015/1115 (rozpozná sám), napätia, prúd, NTC, voliteľný DS18B20 |
| `3_Ochrany.ino` | detekcia slnka, spätný MOSFET, všetky ochrany |
| `4_Nabijanie.ino` | PWM meniča, prúdový limit s teplotným znížením |
| `5_System.ino` | EEPROM (CRC), ventilátor, nočný režim, fázový automat |
| `6_Serial.ino` | sériový výpis a príkazy `?` `s` `h` |
| `7_WiFi.ino` | prístupový bod + web (stav, nastavenia, továrenské) |
| `8_LCD_Menu.ino` | LCD 16x2 a tlačidlá, menu po slovensky |
| `../test/simulacia.cpp` | simulácia na PC (panel, menič, batéria, šum) – 8 scenárov |

## 2. Kompilácia

1. Arduino IDE alebo arduino-cli, doska **ESP32 Dev Module** (jadro esp32 2.x aj 3.x; overené na 3.3.10).
2. Knižnice: **Adafruit ADS1X15**, **LiquidCrystal I2C** (verzia s `lcd.begin()`).
3. S teplomerom na batérii aj **OneWire** a **DallasTemperature**.
4. Pred nahraním zmeň v `MPPT_SK_V2.ino` heslo WiFi `AP_HESLO`.

Overené 2026-12-29: preklad bez chýb (77 % flash), aj variant s DS18B20 (78 %).

## 3. Prvé spustenie – bezpečný postup

1. **Bez batérie, bez panelu**: napájanie z USB. Na sériovom monitore (115200 Bd) skontroluj, že sa našiel ADC (`?`) a teplota chladiča je rozumná (nie chyba TSE).
2. **Laboratórny zdroj namiesto panelu** (napr. 20 V, prúd obmedzený na 1 A). Na výstup dať **žiarovku/odpor + malú batériu** alebo len batériu cez poistku.
3. Over na displeji/webe vstupné a výstupné napätie **voltmetrom**; ak nesedí, uprav `inVoltageDivRatio` / `outVoltageDivRatio`.
4. Prúd: pri vypnutom meniči musí ukazovať 0,0 A (stred snímača sa doladí sám). Pri nabíjaní porovnaj s ampérmetrom.
5. Nastav typ batérie, napätia a prúd (menu alebo web) a až potom pripoj **panel**.
6. Prvý deň sleduj priebeh (sériový výpis alebo web) – fázy BULK → ABSORPCIA → FLOAT.

## 4. Nastavenia

Továrenské = Slavkova testovacia zostava: **AGM 12 V, 14,5 / 13,8 V, min 12,0 V, 5 A**, koncový prúd 0,5 A, systém automaticky.

Odporúčané hodnoty (na 12 V, pri 24 V dvojnásobok) – nastavia sa samy pri zmene typu:

| Typ | Absorpcia | Float | Znova nabiť pod | 0 % | Max. absorpcia | Teplotná kompenzácia |
|---|---|---|---|---|---|---|
| Olovo (mokré) | 14,4 V | 13,5 V | 12,6 V | 11,8 V | 2 h | −18 mV/°C (len s teplomerom) |
| AGM | 14,5 V | 13,8 V | 12,6 V | 12,0 V | 2 h | −18 mV/°C |
| GEL | 14,2 V | 13,8 V | 12,6 V | 11,8 V | 2 h | −18 mV/°C |
| LiFePO4 (4S) | 14,0 V (3,50 V/čl.) | 13,5 V | 13,2 V | 12,0 V | 30 min | žiadna; nabíjanie len 0–45 °C (s teplomerom) |

- Rozsahy sú obmedzené (napr. LiFePO4 absorpcia 13,6–14,6 V), zlú hodnotu firmvér neprijme.
- **LiFePO4 bez floatu**: v menu „Float“ = VYP → po nabití menič stojí (NABITA) a znova nabíja až pod 13,2 V.
- **24 V LiFePO4 (8S, EVE MB31)**: typ LiFePO4, systém 24 V → 28,0 / 27,0 / 26,4 V. BMS musí mať vlastnú ochranu článkov – regulátor vidí len celkové napätie.
- Teplomer na batérii: v `MPPT_SK_V2.ino` nastav `TEPLOMER_BATERIE_PIN` (voľný GPIO, napr. 25 – over na DPS), pull-up 4,7 kΩ na 3,3 V.

## 5. Ako nabíja

1. **BULK** – plný dostupný výkon (MPPT), obmedzený nastaveným prúdom.
2. **ABSORPCIA** – drží absorpčné napätie; končí pri poklese prúdu pod koncový prúd (2 min) alebo po max. čase.
3. **FLOAT** – drží float napätie (olovo udržiava, LiFePO4 len drží, prúd ~0).
4. Pokles pod „Znova nabiť pod“ na 1 min → nový BULK.
5. **Mrak** fázu neresetuje. **Noc** (2 h bez slnka) → ráno nový cyklus; olovo, ktoré je ráno nad 13,2 V, má skrátenú absorpciu (¼ času); LiFePO4 nad prahom ide rovno na float.
6. Noc: menič vypnutý, WiFi vypnutá (režim „len cez deň“), CPU 80 MHz, LCD bez podsvietenia.

## 6. Ochrany

| Kód | Význam | Čo spraví |
|---|---|---|
| OOV | prepätie na výstupe (cieľ + 0,8 V, LiFePO4 + 0,6 V; max 15,8 / 14,8 V) | vypne menič, znova po 10 s a poklese |
| IOV | vstup nad 80 V | vypne |
| IOC / OOC | nadprúd vstup / výstup | vypne |
| OTE | chladič nad max. teplotou (pred tým zníži prúd o posledných 10 °C) | vypne |
| TSE | chyba NTC (odpojený/skrat) | vypne (ak `TEPLOMER_CHLADICA_POVINNY 1`) |
| TBL | LiFePO4 mimo 0–45 °C (len s teplomerom) | nenabíja |
| BNC | batéria nepripojená (< 9 V) | nenabíja |
| ADE | ADC neodpovedá | vypne |

Spätný prúd do panelu bráni predikčná spodná hranica PWM (ako FUGU) a backflow MOSFET.

## 7. Simulácia (test bez hardvéru)

```
cd firmware\test
python -m ziglang c++ -O2 -std=c++17 simulacia.cpp -o simulacia.exe
simulacia.exe
```

Výsledok 2026-12-29: **všetkých 8 scenárov OK** (`vysledok_simulacie.txt`): AGM celý deň, mraky, LiFePO4 s floatom aj bez, 24 V, odpojenie batérie, účinnosť MPPT (100 W: 99 %, 20 % slnka: 95 %, 10 W panel: 85 %), 3 dni so záťažou.
Simulácia je model – na skutočnej DPS treba overiť hlavne šum prúdu pri malom paneli a reakciu na odpojenie batérie.

## 8. Rozdiely oproti starším verziám

- **V1.2**: opravené prehodené piny NTC/ADC_ALERT (34/35), znamienko napäťovej regulácie, doplnená predikčná PWM, ochrany sa už nevypínajú „detekciou anomálií“.
- **V1.12**: ide preložiť, predvolené 12 V namiesto 24 V, fázy nabíjania, LiFePO4, slovenské menu.
- **FUGU V1.10**: rovnaký hardvér a regulácia (PPWM, CC/CV/MPPT), navyše fázy, profily batérií, nočný režim, ukladanie s CRC.

## 9. Otázky k hardvéru (overiť na DPS)

1. Typ ADC – ADS1015 alebo ADS1115 (firmvér rozpozná sám, ale dobré vedieť).
2. NTC na chladiči 10 kΩ? (inak zmeniť `ntcResistance`).
3. Deliče napätia – zmerať a doladiť `inVoltageDivRatio` / `outVoltageDivRatio`.
4. Voľný GPIO pre DS18B20 na batérii.
5. LCD na I2C adrese 0x27.

## 10. Obmedzenia

- 48 V systém nie je podporovaný (24 V max).
- Kľudový odber závisí od hardvéru (ACS712 ≈ 10 mA, stabilizátory, LCD) – firmvér v noci šetrí, čo môže.
- Výstupný prúd sa počíta z vstupného výkonu (snímač je len na vstupe).
