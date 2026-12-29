// ============================================================================
//  4_Nabijanie – riadenie synchrónneho meniča (MPPT + CC + CV)
//  Fázy nabíjania rieši stavový automat v logika.h (volaný z 5_System každých 250 ms),
//  tu sa v každej slučke len reguluje PWM na cieľové napätie/prúd fázy.
// ============================================================================

void zapisPWM(int strieda) {
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcWrite(buck_IN, strieda);
#else
  ledcWrite(0, strieda);
#endif
}

void buck_Enable() {
  buckEnable = true;
  digitalWrite(buck_EN, HIGH);
  digitalWrite(LED, HIGH);
}

void buck_Disable() {
  buckEnable = false;
  digitalWrite(buck_EN, LOW);      // IR2104 SD → oba MOSFETy vypnuté
  digitalWrite(LED, LOW);
  PWM = 0;
  zapisPWM(0);
  REC = true;                      // pri ďalšom štarte začať od predikčného PWM
  mpptReset(mppt);
}

// PWM sa NIKDY nepustí pod predikčnú hranicu (≈ Vout/Vin) – inak by synchrónny
// menič ťahal prúd z batérie späť (chyba V1.2: štart od PWM 0).
void PWM_Modulation() {
  PPWM = predikcnePWM(voltageInput, voltageOutput, pwmMax, pwmMaxLimited);
  if (PWM < PPWM) PWM = PPWM;
  if (PWM > pwmMaxLimited) PWM = pwmMaxLimited;
  zapisPWM(PWM);
  if (!buckEnable) buck_Enable();
}

// Prúdový limit znížený pri vysokej teplote chladiča (posledných 10 °C pred vypnutím).
float prudovyLimit() {
  float limit = nast.iNab;
  float doVypnutia = nast.maxTepl - teplotaChladic;
  if (doVypnutia < 10.0f) limit *= obmedz(doVypnutia / 10.0f, 0.2f, 1.0f);
  return limit;
}

void Charging_Algorithm() {
  if (!nabijanieMozne() || automat.faza == FAZA_POKOJ) {
    if (buckEnable) buck_Disable();
    return;
  }
  if (REC) {                                       // (re)štart meniča
    REC = false;
    PWM = predikcnePWM(voltageInput, voltageOutput, pwmMax, pwmMaxLimited);
    mpptReset(mppt);
    mppt.pPrev = 0;
    mppt.smer = +1;
  }
  VstupRegulacia r;
  r.vIn  = voltageInput;
  r.vOut = voltageOutput;
  r.iOut = iOutRychly;
  r.pIn  = powerInput;
  r.ciel = cielPreFazu(automat, nast, teplotaBaterie, teplotaBaterieOk, nasobok);
  r.iLimit = prudovyLimit();
  r.nas  = nasobok;
  PWM = regulacnyKrok(PWM, r, mppt);
  PWM_Modulation();
}
