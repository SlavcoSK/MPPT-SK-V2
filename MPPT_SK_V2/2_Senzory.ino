// ============================================================================
//  2_Senzory – meranie napätí, prúdu, teplôt, filtrovanie, určenie systému 12/24 V
// ============================================================================

#if TEPLOMER_BATERIE_PIN >= 0
#include <OneWire.h>
#include <DallasTemperature.h>
OneWire           oneWireBat(TEPLOMER_BATERIE_PIN);
DallasTemperature teplomerBat(&oneWireBat);
#endif

static const uint8_t ADC_ADRESA = 0x48;

bool adcPritomny() {
  Wire.beginTransmission(ADC_ADRESA);
  return Wire.endTransmission() == 0;
}

// Rozpoznanie ADS1015 / ADS1115: ADS1015 je 12-bitový a v 16-bitovom registri
// má najnižšie 4 bity vždy nulové. Čítame cez objekt ADS1115 (pomalší, funguje pre oba).
void ADC_Init() {
  adcOk = adcPritomny();
  if (!adcOk) {
    ADE = 1;
    Serial.println("> CHYBA: prevodník ADS1x15 na adrese 0x48 nenájdený – nabíjanie zablokované");
    return;
  }
  uint8_t typ = nast.adcTyp;
  if (typ == 0) {
    ads1115.begin(ADC_ADRESA);
    ads1115.setGain(GAIN_TWO);
    int nenulove = 0, sNizkymiBitmi = 0;
    const uint8_t kanaly[3] = {2, 1, 3};       // 2 = snímač prúdu (vždy ~1,9 V)
    for (int k = 0; k < 3; k++) {
      for (int i = 0; i < 6; i++) {
        int16_t r = ads1115.readADC_SingleEnded(kanaly[k]);
        if (r != 0) { nenulove++; if (r & 0x0F) sNizkymiBitmi++; }
      }
    }
    if (sNizkymiBitmi > 0) typ = 2;
    else typ = 1;                               // nuly v dolných bitoch (alebo nič) → ADS1015 ako FUGU
    Serial.printf("> ADC rozpoznaný automaticky: %s (vzorky %d/%d)\n",
                  typ == 2 ? "ADS1115" : "ADS1015", sNizkymiBitmi, nenulove);
  }
  if (typ == 2) {
    ads = &ads1115; adcJe1115 = true;
    ads1115.begin(ADC_ADRESA);
    ads1115.setGain(GAIN_TWO);                  // ±2,048 V ako FUGU
    ads1115.setDataRate(RATE_ADS1115_860SPS);   // inak je predvolených 128 SPS = pomalá slučka
  } else {
    ads = &ads1015; adcJe1115 = false;
    ads1015.begin(ADC_ADRESA);
    ads1015.setGain(GAIN_TWO);
    ads1015.setDataRate(RATE_ADS1015_1600SPS);
  }
  ADE = 0;
}

void Teplomer_Init() {
#if TEPLOMER_BATERIE_PIN >= 0
  teplomerBat.begin();
  teplomerBat.setWaitForConversion(false);
  teplomerBat.requestTemperatures();
  Serial.printf("> Teplomer batérie DS18B20 na GPIO%d, nájdených: %d\n",
                TEPLOMER_BATERIE_PIN, teplomerBat.getDeviceCount());
#else
  Serial.println("> Teplomer batérie: nie je – teplotná kompenzácia vypnutá");
#endif
}

void Teplomer_Citaj() {               // volá sa každé 2 s
#if TEPLOMER_BATERIE_PIN >= 0
  float t = teplomerBat.getTempCByIndex(0);
  teplotaBaterieOk = (t > -40.0f && t < 85.0f);   // -127 = nepripojený, 85 = nezmeraná
  if (teplotaBaterieOk) teplotaBaterie = t;
  teplomerBat.requestTemperatures();
#endif
}

void Read_Sensors() {
  // ---------------- NTC na chladiči (priemer z 200 vzoriek, 1 vzorka za slučku)
  static uint32_t tsSucet = 0;
  static int      tsPocet = 0;
  static bool     tsPrve  = true;
  tsSucet += analogRead(TempSensor);
  tsPocet++;
  if (tsPocet >= (nocnyRezim ? 5 : 200)) {
    float TS = (float)tsSucet / tsPocet;
    tsSucet = 0; tsPocet = 0;
    if (TS < 30.0f || TS > 4060.0f) {
      TSE = 1;                                       // odpojený alebo skratovaný NTC / zlý pin
    } else {
      TSE = 0;
      float lg = log(ntcResistance * (4095.0f / TS - 1.0f));
      teplotaChladic = (int)(1.0f / (1.009249522e-03f + 2.378405444e-04f * lg + 2.019202697e-07f * lg * lg * lg) - 273.15f);
    }
    tsPrve = false;
  }
  (void)tsPrve;

  // ---------------- napätia a prúd cez ADS1x15 (kanály ako FUGU: 3 = vstup, 1 = výstup, 2 = prúd)
  if (ADE) {
    voltageInput = voltageOutput = currentInput = currentOutput = powerInput = powerOutput = 0;
    return;
  }
  float VSI = 0, VSO = 0, CSI = 0;
  for (int i = 0; i < 3; i++) {
    VSI += ads->computeVolts(ads->readADC_SingleEnded(3));
    VSO += ads->computeVolts(ads->readADC_SingleEnded(1));
  }
  for (int i = 0; i < 4; i++) {
    CSI += ads->computeVolts(ads->readADC_SingleEnded(2));
  }
  voltageInput  = (VSI / 3.0f) * inVoltageDivRatio;
  voltageOutput = (VSO / 3.0f) * outVoltageDivRatio;
  float CSI_converted = (CSI / 4.0f) * 1.3300f;

  // automatická kalibrácia nuly snímača prúdu – len keď menič stojí aspoň 300 ms
  static unsigned long buckVypnutyOd = 0;
  if (buckEnable) buckVypnutyOd = millis();
  if (!buckEnable && millis() - buckVypnutyOd > 300) {
    float novy = CSI_converted - 0.003f;
    if (novy > 2.2f && novy < 2.8f) currentMidPoint = 0.95f * currentMidPoint + 0.05f * novy;
  }

  currentInput = (currentMidPoint - CSI_converted) / currentSensV;
  if (currentInput < 0) currentInput = 0;
  if (!buckEnable) currentInput = 0;                // bez meniča nemôže tiecť – len šum
  powerInput  = voltageInput * currentInput;
  powerOutput = powerInput * efficiencyRate;
  currentOutput = (voltageOutput > 1.0f) ? powerOutput / voltageOutput : 0;
  iOutRychly = 0.8f * iOutRychly + 0.2f * currentOutput;
}

// Volá sa každých 250 ms zo System_Processes: filtre, určenie 12/24 V, energia.
void Senzory_Rutina(float dt) {
  // filtre
  if (vBatF <= 0.1f) vBatF = voltageOutput;
  vBatF = 0.75f * vBatF + 0.25f * voltageOutput;     // ~1 s
  iOutF = 0.90f * iOutF + 0.10f * currentOutput;     // ~2,5 s

  // kontrola, či ADC stále odpovedá
  static int adcVypadky = 0;
  if (adcOk) {
    if (!adcPritomny()) { if (++adcVypadky >= 3) ADE = 1; }
    else { adcVypadky = 0; }
  }

  // určenie systému 12 / 24 V
  static int stabilne = 0, bezBaterie = 0;
  if (nast.systemV != 0) {
    systemVolty = nast.systemV; systemUrceny = true; SYV = 0;
  } else {
    if (voltageOutput < vBatNiet) {
      if (++bezBaterie > 40) { systemUrceny = false; stabilne = 0; }   // 10 s bez batérie → znova určiť
    } else {
      bezBaterie = 0;
    }
    if (!systemUrceny && !buckEnable && voltageOutput >= vBatNiet) {
      if (fabsf(voltageOutput - vBatF) < 0.2f) stabilne++; else stabilne = 0;
      if (stabilne >= 8) {                                // 2 s stabilné
        if (vBatF < 18.0f)      { systemVolty = 12; systemUrceny = true; SYV = 0; }
        else if (vBatF < 36.0f) { systemVolty = 24; systemUrceny = true; SYV = 0; }
        else                    { SYV = 1; }                // 48 V FUGU nezvládne (max. výstup ~50 V)
        if (systemUrceny) Serial.printf("> Systém určený automaticky: %d V (batéria %.2f V)\n", systemVolty, vBatF);
      }
    }
  }
  nasobok = systemUrceny ? systemVolty / 12.0f : 1.0f;

  // energia
  Wh     += powerInput * dt / 3600.0;
  WhDnes += powerInput * dt / 3600.0;
  batteryPercent = percentaBaterie(nast, vBatF, nasobok);

  // teplomer batérie
  static float tTepl = 0;
  tTepl += dt;
  if (tTepl >= 2.0f) { tTepl = 0; Teplomer_Citaj(); }
}
