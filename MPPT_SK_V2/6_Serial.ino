// ============================================================================
//  6_Serial – výpis na sériovú linku (115200 Bd) a jednoduché príkazy
//   ?  podrobný stav        s  nastavenia        h  pomoc
// ============================================================================

void vypisStav() {
  Serial.println("------------------------------------------------------------");
  Serial.printf("Stav: %s\n", popisStavu().c_str());
  Serial.printf("PV: %.2f V  %.2f A  %.1f W   | batéria: %.2f V  %.2f A (filtr. %.2f V %.2f A)\n",
                voltageInput, currentInput, powerInput, voltageOutput, currentOutput, vBatF, iOutF);
  Serial.printf("Batéria: %s %d V (%s), cieľ %.2f V, limit %.1f A, %d %%\n",
                PROFILY[nast.typ].nazov, systemVolty, nast.systemV ? "nastavené" : "automaticky",
                cielPreFazu(automat, nast, teplotaBaterie, teplotaBaterieOk, nasobok), prudovyLimit(), batteryPercent);
  Serial.printf("Fáza: %s, absorpcia %.0f/%.0f s, koncový prúd %.0f s, noc %s\n",
                nazovFazy(automat.faza), automat.tAbs, automat.absLimitS, automat.tKoniec, automat.noc ? "áno" : "nie");
  Serial.printf("PWM %d (PPWM %d, max %d), menič %s, vstupný MOSFET %s, slnko %s\n",
                PWM, PPWM, pwmMaxLimited, buckEnable ? "ZAP" : "VYP", bypassEnable ? "ZAP" : "VYP", slnko ? "áno" : "nie");
  Serial.printf("Chladič %d °C (vent. %s), batéria %s, ADC %s, nula prúdu %.4f V, slučka %lu us\n",
                teplotaChladic, fanStatus ? "ZAP" : "VYP",
                teplotaBaterieOk ? String(teplotaBaterie, 1).c_str() : "--",
                ADE ? "CHYBA" : (adcJe1115 ? "ADS1115" : "ADS1015"), currentMidPoint, loopTimeUs);
  Serial.printf("Energia dnes %.1f Wh, spolu %.3f kWh, beží %lu s\n", WhDnes, Wh / 1000.0, casZapnutiaS);
  Serial.println("------------------------------------------------------------");
}

void vypisNastavenia() {
  Serial.println("Nastavenia (napätia na 12 V; pri 24 V ×2):");
  Serial.printf("  typ %s, systém %s\n", PROFILY[nast.typ].nazov,
                nast.systemV == 0 ? "AUTO" : (nast.systemV == 12 ? "12 V" : "24 V"));
  Serial.printf("  absorpcia %.2f V, float %.2f V (%s), znova nabiť pod %.2f V, 0 %% pri %.2f V\n",
                nast.vAbs, nast.vFloat, nast.floatZap ? "zap" : "vyp", nast.vRebulk, nast.vMin);
  Serial.printf("  prúd %.1f A, koncový %.1f A, max. absorpcia %u min\n", nast.iNab, nast.iKoniec, nast.absMaxMin);
  Serial.printf("  ventilátor od %u °C, vypnutie pri %u °C, WiFi %u, podsvietenie %u, serial %u, ADC %u\n",
                nast.ventTepl, nast.maxTepl, nast.wifiRezim, nast.podsvietenie, nast.serialRezim, nast.adcTyp);
}

void prikazySerial() {
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '?') vypisStav();
    else if (c == 's' || c == 'S') vypisNastavenia();
    else if (c == 'h' || c == 'H') {
      Serial.println("Príkazy: ? = stav, s = nastavenia, h = pomoc. Nastavenia meň v LCD menu alebo na webe (WiFi MPPT-Regulator, http://192.168.4.1).");
    }
  }
}

void Onboard_Telemetry() {
  prikazySerial();
  unsigned long teraz = millis();
  if (nast.serialRezim == 0) return;
  if (nast.serialRezim == 1) {
    if (teraz - prevSerialMillis < (nocnyRezim ? 10000UL : 1000UL)) return;
    prevSerialMillis = teraz;
    const char* ch = textChyby();
    Serial.printf("PV %5.2fV %5.2fA %5.1fW | BAT %5.2fV %5.2fA | %-9s | PWM %4d | %2dC | %s\n",
                  voltageInput, currentInput, powerInput, voltageOutput, currentOutput,
                  nazovFazy(automat.faza), PWM, teplotaChladic,
                  ch[0] ? ch : (slnko ? "ok" : (nocnyRezim ? "noc" : "bez slnka")));
  } else {
    static bool hlavicka = false;
    if (!hlavicka) { Serial.println("ms;Vin;Iin;Pin;Vout;Iout;VbatF;IoutF;faza;PWM;PPWM;Tchl;ERR"); hlavicka = true; }
    if (teraz - prevSerialMillis < 250) return;
    prevSerialMillis = teraz;
    Serial.printf("%lu;%.3f;%.3f;%.2f;%.3f;%.3f;%.3f;%.3f;%d;%d;%d;%d;%d\n",
                  teraz, voltageInput, currentInput, powerInput, voltageOutput, currentOutput,
                  vBatF, iOutF, (int)automat.faza, PWM, PPWM, teplotaChladic, ERR);
  }
}
