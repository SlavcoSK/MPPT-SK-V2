// ============================================================================
//  5_System – rutina každých 250 ms: fázy nabíjania, ventilátor, nočný režim,
//  nastavenia v EEPROM (s kontrolným súčtom), zmeny z webu.
// ============================================================================

portMUX_TYPE muxNastavenia = portMUX_INITIALIZER_UNLOCKED;

void ulozNastavenia() {
  nast.crc = crc32Nastavenia(nast);
  EEPROM.put(0, nast);
  EEPROM.commit();
}

void nacitajNastavenia() {
  EEPROM.get(0, nast);
  if (nast.magic != NAST_MAGIC || nast.verzia != NAST_VERZIA || nast.crc != crc32Nastavenia(nast)) {
    predvoleneNastavenia(nast);
    ulozNastavenia();
    Serial.println("> Nastavenia: EEPROM prázdna alebo poškodená → továrenské (AGM 12 V, 14,5/13,8 V, 5 A)");
  } else {
    if (skontrolujNastavenia(nast)) { ulozNastavenia(); Serial.println("> Nastavenia: niektoré hodnoty boli mimo rozsahu – opravené"); }
    Serial.printf("> Nastavenia načítané: %s, abs %.2f V, float %.2f V, %.1f A (na 12 V)\n",
                  PROFILY[nast.typ].nazov, nast.vAbs, nast.vFloat, nast.iNab);
  }
}

// Bezpečné prevzatie nových nastavení (z menu alebo webu). Volať len z jadra 1.
void prevezmiNastavenia(Nastavenia nove) {
  bool zmenaTypu = (nove.typ != nast.typ);
  if (zmenaTypu) nacitajOdporucane(nove, nove.typ);     // nový typ = vždy odporúčané napätia
  skontrolujNastavenia(nove);
  bool zmenaSystemu = (nove.systemV != nast.systemV);
  portENTER_CRITICAL(&muxNastavenia);
  nast = nove;
  portEXIT_CRITICAL(&muxNastavenia);
  ulozNastavenia();
  if (zmenaTypu) startAutomatu(automat, nast);
  if (zmenaSystemu) { systemUrceny = false; if (buckEnable) buck_Disable(); }
  Serial.println("> Nastavenia uložené");
}

void tovarenskeNastavenia() {
  Nastavenia n;
  predvoleneNastavenia(n);
  portENTER_CRITICAL(&muxNastavenia);
  nast = n;
  portEXIT_CRITICAL(&muxNastavenia);
  ulozNastavenia();
  startAutomatu(automat, nast);
  systemUrceny = false;
  if (buckEnable) buck_Disable();
  Serial.println("> Továrenské nastavenia obnovené");
}

// Kópia nastavení pre jadro 0 (web).
Nastavenia kopiaNastaveni() {
  portENTER_CRITICAL(&muxNastavenia);
  Nastavenia n = nast;
  portEXIT_CRITICAL(&muxNastavenia);
  return n;
}

// Web (jadro 0) odovzdá zmenu – prevezme ju jadro 1 v rutine.
void webPoslalNastavenia(const Nastavenia& n) {
  portENTER_CRITICAL(&muxNastavenia);
  nastZWebu = n;
  zmenaZWebu = true;
  portEXIT_CRITICAL(&muxNastavenia);
}

void ventilator() {
  if (teplotaChladic >= nast.ventTepl) fanStatus = true;
  else if (teplotaChladic < nast.ventTepl - 5) fanStatus = false;
  digitalWrite(FAN, fanStatus);
}

void nocnyRezimRiadenie() {
  // úsporný režim: noc, alebo 10 min bez slnka
  bool noc = automat.noc || (!slnko && automat.tTma > 600.0f);
  if (noc != nocnyRezim) {
    nocnyRezim = noc;
    if (nocnyRezim) {
      setCpuFrequencyMhz(80);
      Serial.println("> Nočný režim – úspora energie");
    } else {
      setCpuFrequencyMhz(240);
      Serial.println("> Deň – plný výkon");
    }
  }
}

void System_Processes() {
  unsigned long teraz = millis();
  if (teraz - prevRoutineMillis < 250) return;
  float dt = (teraz - prevRoutineMillis) / 1000.0f;
  if (dt > 2.0f) dt = 2.0f;
  prevRoutineMillis = teraz;
  casZapnutiaS = teraz / 1000;

  Senzory_Rutina(dt);

  // fázy nabíjania
  bool bolaNoc = automat.noc;
  Faza predtym = automat.faza;
  VstupAutomat in;
  in.vBat = vBatF; in.iBat = iOutF;
  in.slnko = slnko;
  in.nabija = nabijanieMozne();
  in.tBat = teplotaBaterie; in.tBatOk = teplotaBaterieOk;
  krokAutomatu(automat, nast, in, nasobok, dt);
  if (bolaNoc && !automat.noc) {
    WhDnes = 0;
    Serial.println("> Ráno – nový cyklus nabíjania");
  }
  if (predtym != automat.faza) {
    Serial.printf("> Fáza: %s → %s (batéria %.2f V, %.2f A)\n",
                  nazovFazy(predtym), nazovFazy(automat.faza), vBatF, iOutF);
  }

  ventilator();
  nocnyRezimRiadenie();

  // zmeny z webu
  if (zmenaZWebu) {
    portENTER_CRITICAL(&muxNastavenia);
    Nastavenia n = nastZWebu;
    zmenaZWebu = false;
    portEXIT_CRITICAL(&muxNastavenia);
    prevezmiNastavenia(n);
  }
  if (tovarenskeZWebu) { tovarenskeZWebu = false; tovarenskeNastavenia(); }
}
