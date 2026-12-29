// ============================================================================
//  8_LCD_Menu – LCD 16x2 a 4 tlačidlá (bez blokovania – nabíjanie beží aj v menu)
//
//  Hlavné obrazovky:  VĽAVO/VPRAVO = listovanie, SELECT = nastavenia
//  Nastavenia:        VĽAVO/VPRAVO = položka, SELECT = upraviť, SPÄŤ = von
//  Úprava:            VĽAVO/VPRAVO = hodnota (podržať = rýchlo), SELECT = uložiť, SPÄŤ = zrušiť
//  Menu sa samo zavrie po 60 s bez stlačenia. LCD nevie diakritiku → texty bez nej.
// ============================================================================

enum { T_ZIADNE = 0, T_VLAVO, T_VPRAVO, T_SPAT, T_SELECT };

enum {
  P_TYP = 0, P_SYSTEM, P_VABS, P_VFLOAT, P_FLOATZAP, P_VREBULK, P_VMIN, P_INAB, P_IKON, P_ABSCAS,
  P_VENT, P_MAXT, P_WIFI, P_PODSV, P_SERIAL, P_ADC, P_TOVAR, P_INFO, P_POCET
};
const char* const NAZVY_POLOZIEK[P_POCET] = {
  "Typ baterie", "System napatia", "Absorpcia", "Float napatie", "Float", "Znova nabit pod",
  "Baterie 0% pri", "Max nabij. prud", "Koncovy prud", "Max cas absorp.", "Ventilator od",
  "Vypnut pri tepl.", "WiFi", "Podsvietenie", "Seriova linka", "Prevodnik ADC",
  "Tovarenske nast.", "Info firmver"
};

const int POCET_OBRAZOVIEK = 5;
int  obrazovka = 0;
int  menuRezim = 0;           // 0 = hlavné obrazovky, 1 = výber položky, 2 = úprava
int  polozka = 0;
Nastavenia upr;               // upravovaná kópia nastavení
bool podsvietenieZap = true;
unsigned long poslednyStisk = 0, poslednyLCD = 0, spravaDo = 0;
char spravaR0[17] = "", spravaR1[17] = "";

void LCD_Init() {
  lcd.begin();                 // knižnica LiquidCrystal I2C 1.1.2 (ako FUGU)
  lcd.backlight();
  lcd.clear();
  lcd.setCursor(0, 0); lcd.print("MPPT SK  V"); lcd.print(FW_VERZIA);
  lcd.setCursor(0, 1); lcd.print(ADE ? "CHYBA ADC!" : (adcJe1115 ? "ADS1115" : "ADS1015"));
  delay(1200);
  lcd.clear();
  poslednyStisk = millis();
}

// ---------------------------------------------------------------- tlačidlá
int citajTlacidla() {
  static const uint8_t piny[4] = {buttonLeft, buttonRight, buttonBack, buttonSelect};
  static bool predtym[4] = {false, false, false, false};
  static unsigned long stlaceneOd[4] = {0, 0, 0, 0}, opakovanie[4] = {0, 0, 0, 0};
  static unsigned long posledneCitanie = 0;
  unsigned long t = millis();
  if (t - posledneCitanie < 20) return T_ZIADNE;      // jednoduché odrušenie zákmitov
  posledneCitanie = t;
  int udalost = T_ZIADNE;
  for (int i = 0; i < 4; i++) {
    bool stav = digitalRead(piny[i]) == HIGH;          // FUGU: stlačené = 1
    if (stav && !predtym[i]) {
      stlaceneOd[i] = t; opakovanie[i] = t;
      if (udalost == T_ZIADNE) udalost = i + 1;
    } else if (stav && i < 2 && t - stlaceneOd[i] > 600 && t - opakovanie[i] > 120) {
      opakovanie[i] = t;                                // podržané VĽAVO/VPRAVO = rýchle opakovanie
      if (udalost == T_ZIADNE) udalost = i + 1;
    }
    predtym[i] = stav;
  }
  return udalost;
}

// ---------------------------------------------------------------- pomocné výpisy
void riadok(int r, const char* text) {
  char buf[17];
  snprintf(buf, sizeof(buf), "%-16s", text);
  lcd.setCursor(0, r);
  lcd.print(buf);
}

void sprava(const char* r0, const char* r1, unsigned long ms) {
  strncpy(spravaR0, r0, 16); spravaR0[16] = 0;
  strncpy(spravaR1, r1, 16); spravaR1[16] = 0;
  spravaDo = millis() + ms;
}

float nasobokPreUpravu() {
  return (upr.systemV != 0) ? upr.systemV / 12.0f : nasobok;
}

void textHodnoty(int p, char* buf, size_t n) {
  float nas = nasobokPreUpravu();
  switch (p) {
    case P_TYP:      snprintf(buf, n, "%s", PROFILY[upr.typ].nazov); break;
    case P_SYSTEM:   if (upr.systemV == 0) snprintf(buf, n, "AUTO (%dV)", systemUrceny ? systemVolty : 0);
                     else snprintf(buf, n, "%dV", upr.systemV); break;
    case P_VABS:     snprintf(buf, n, "%.2f V", upr.vAbs * nas); break;
    case P_VFLOAT:   snprintf(buf, n, "%.2f V", upr.vFloat * nas); break;
    case P_FLOATZAP: snprintf(buf, n, "%s", upr.floatZap ? "ZAP" : "VYP (stop)"); break;
    case P_VREBULK:  snprintf(buf, n, "%.2f V", upr.vRebulk * nas); break;
    case P_VMIN:     snprintf(buf, n, "%.2f V", upr.vMin * nas); break;
    case P_INAB:     snprintf(buf, n, "%.1f A", upr.iNab); break;
    case P_IKON:     snprintf(buf, n, "%.1f A", upr.iKoniec); break;
    case P_ABSCAS:   snprintf(buf, n, "%u min", upr.absMaxMin); break;
    case P_VENT:     snprintf(buf, n, "%u C", upr.ventTepl); break;
    case P_MAXT:     snprintf(buf, n, "%u C", upr.maxTepl); break;
    case P_WIFI:     snprintf(buf, n, "%s", upr.wifiRezim == 0 ? "VYP" : (upr.wifiRezim == 1 ? "STALE" : "LEN CEZ DEN")); break;
    case P_PODSV:    snprintf(buf, n, "%s", upr.podsvietenie == 0 ? "STALE" : (upr.podsvietenie == 1 ? "30 s" : "5 min")); break;
    case P_SERIAL:   snprintf(buf, n, "%s", upr.serialRezim == 0 ? "VYP" : (upr.serialRezim == 1 ? "PREHLAD" : "CSV")); break;
    case P_ADC:      snprintf(buf, n, "%s", upr.adcTyp == 0 ? "AUTO" : (upr.adcTyp == 1 ? "ADS1015" : "ADS1115")); break;
    case P_TOVAR:    snprintf(buf, n, "%s", menuRezim == 2 ? "potvrd SELECT" : "stlac SELECT"); break;
    case P_INFO:     snprintf(buf, n, "V%s %s", FW_VERZIA, FW_DATUM); break;
  }
}

void zmenHodnotu(int p, int smer) {
  const ProfilBaterie& pr = PROFILY[upr.typ];
  switch (p) {
    case P_TYP:      upr.typ = (upr.typ + BAT_POCET + smer) % BAT_POCET; nacitajOdporucane(upr, upr.typ); break;
    case P_SYSTEM:   upr.systemV = (upr.systemV == 0) ? (smer > 0 ? 12 : 24)
                                 : (upr.systemV == 12 ? (smer > 0 ? 24 : 0) : (smer > 0 ? 0 : 12)); break;
    case P_VABS:     upr.vAbs    = obmedz(upr.vAbs + smer * 0.05f, pr.vAbsMin, pr.vAbsMax); break;
    case P_VFLOAT:   upr.vFloat  = obmedz(upr.vFloat + smer * 0.05f, pr.vFloatMin, fminf(pr.vFloatMax, upr.vAbs)); break;
    case P_FLOATZAP: upr.floatZap = !upr.floatZap; break;
    case P_VREBULK:  upr.vRebulk = obmedz(upr.vRebulk + smer * 0.05f, 11.0f, upr.vFloat - 0.2f); break;
    case P_VMIN:     upr.vMin    = obmedz(upr.vMin + smer * 0.05f, 10.0f, upr.vRebulk - 0.2f); break;
    case P_INAB:     upr.iNab    = obmedz(upr.iNab + smer * 0.5f, I_NAB_MIN, I_NAB_MAX); break;
    case P_IKON:     upr.iKoniec = obmedz(upr.iKoniec + smer * 0.1f, I_KON_MIN, fminf(I_KON_MAX, upr.iNab * 0.5f)); break;
    case P_ABSCAS:   { int v = upr.absMaxMin + smer * 10; upr.absMaxMin = (uint16_t)(v < 10 ? 10 : (v > 480 ? 480 : v)); } break;
    case P_VENT:     { int v = upr.ventTepl + smer; upr.ventTepl = (uint8_t)(v < 30 ? 30 : (v > 80 ? 80 : v)); } break;
    case P_MAXT:     { int v = upr.maxTepl + smer; upr.maxTepl = (uint8_t)(v < 50 ? 50 : (v > 100 ? 100 : v)); } break;
    case P_WIFI:     upr.wifiRezim = (upr.wifiRezim + 3 + smer) % 3; break;
    case P_PODSV:    upr.podsvietenie = (upr.podsvietenie + 3 + smer) % 3; break;
    case P_SERIAL:   upr.serialRezim = (upr.serialRezim + 3 + smer) % 3; break;
    case P_ADC:      upr.adcTyp = (upr.adcTyp + 3 + smer) % 3; break;
    default: break;
  }
}

// ---------------------------------------------------------------- hlavné obrazovky
void kresliObrazovku() {
  char r0[24], r1[24];
  switch (obrazovka) {
    case 0:
      snprintf(r0, sizeof(r0), "PV%5.1fV %5.0fW", voltageInput, powerInput);
      if (BNC) snprintf(r1, sizeof(r1), "AK  -- BEZ BAT.");
      else     snprintf(r1, sizeof(r1), "AK%5.2fV %5.1fA", voltageOutput, currentOutput);
      break;
    case 1: {
      const char* ch = textChyby();
      if (ch[0])               snprintf(r0, sizeof(r0), "CHYBA %s", ch);
      else if (!systemUrceny)  snprintf(r0, sizeof(r0), "URCUJEM SYSTEM");
      else if (TBL)            snprintf(r0, sizeof(r0), "TEPLOTA BATERIE");
      else if (nocnyRezim)     snprintf(r0, sizeof(r0), "NOC  %s", nazovFazy(automat.faza));
      else if (!slnko)         snprintf(r0, sizeof(r0), "CAKAM NA SLNKO");
      else                     snprintf(r0, sizeof(r0), "%s", nazovFazy(automat.faza));
      snprintf(r1, sizeof(r1), "%-7s %2dV %3d%%", PROFILY[nast.typ].nazov, systemVolty, batteryPercent);
    } break;
    case 2:
      snprintf(r0, sizeof(r0), "Dnes %8.1fWh", WhDnes);
      snprintf(r1, sizeof(r1), "Spolu %7.2fkWh", Wh / 1000.0);
      break;
    case 3:
      snprintf(r0, sizeof(r0), "Chladic %3dC %s", teplotaChladic, fanStatus ? "VENT" : "");
      if (teplotaBaterieOk) snprintf(r1, sizeof(r1), "Bateria %5.1fC", teplotaBaterie);
      else                  snprintf(r1, sizeof(r1), "Bateria   --");
      break;
    default:
      snprintf(r0, sizeof(r0), "NASTAVENIA");
      snprintf(r1, sizeof(r1), "stlac SELECT");
      break;
  }
  riadok(0, r0);
  riadok(1, r1);
}

void kresliMenu() {
  char hodnota[20], r1[24];
  riadok(0, NAZVY_POLOZIEK[polozka]);
  textHodnoty(polozka, hodnota, sizeof(hodnota));
  snprintf(r1, sizeof(r1), "%s%s", menuRezim == 2 ? ">" : "=", hodnota);
  riadok(1, r1);
}

// ---------------------------------------------------------------- podsvietenie
void podsvietenieRiadenie(bool stisk) {
  unsigned long t = millis();
  if (stisk && !podsvietenieZap) { lcd.backlight(); podsvietenieZap = true; }
  unsigned long limit = (nast.podsvietenie == 1) ? 30000UL : 300000UL;
  bool vypnut = (nast.podsvietenie != 0 && t - poslednyStisk > limit) ||
                (nocnyRezim && nast.podsvietenie == 0 && t - poslednyStisk > 300000UL);
  if (vypnut && podsvietenieZap && menuRezim == 0) { lcd.noBacklight(); podsvietenieZap = false; }
}

// ---------------------------------------------------------------- hlavná funkcia
void LCD_Menu() {
  int u = citajTlacidla();
  unsigned long t = millis();
  bool prekresli = false;

  if (u != T_ZIADNE) {
    bool boloZhasnute = !podsvietenieZap;
    poslednyStisk = t;
    podsvietenieRiadenie(true);
    prekresli = true;
    if (boloZhasnute) u = T_ZIADNE;               // prvé stlačenie len rozsvieti
    spravaDo = 0;
  } else {
    podsvietenieRiadenie(false);
  }

  // automatické zatvorenie menu po 60 s
  if (menuRezim != 0 && t - poslednyStisk > 60000UL) { menuRezim = 0; obrazovka = 0; prekresli = true; }

  switch (menuRezim) {
    case 0:
      if (u == T_VPRAVO) obrazovka = (obrazovka + 1) % POCET_OBRAZOVIEK;
      else if (u == T_VLAVO) obrazovka = (obrazovka + POCET_OBRAZOVIEK - 1) % POCET_OBRAZOVIEK;
      else if (u == T_SPAT) obrazovka = 0;
      else if (u == T_SELECT) { menuRezim = 1; polozka = 0; upr = nast; }
      break;
    case 1:
      if (u == T_VPRAVO) polozka = (polozka + 1) % P_POCET;
      else if (u == T_VLAVO) polozka = (polozka + P_POCET - 1) % P_POCET;
      else if (u == T_SPAT) { menuRezim = 0; obrazovka = 0; }
      else if (u == T_SELECT && polozka != P_INFO) { upr = nast; menuRezim = 2; }
      break;
    case 2:
      if (u == T_VPRAVO) zmenHodnotu(polozka, +1);
      else if (u == T_VLAVO) zmenHodnotu(polozka, -1);
      else if (u == T_SPAT) { upr = nast; menuRezim = 1; sprava("ZRUSENE", "", 800); }
      else if (u == T_SELECT) {
        if (polozka == P_TOVAR) { tovarenskeNastavenia(); sprava("TOVARENSKE", "NASTAVENIA", 1500); }
        else {
          prevezmiNastavenia(upr);
          if (polozka == P_TYP) sprava("ULOZENE", "odporucane hodn.", 1500);
          else if (polozka == P_ADC) sprava("ULOZENE", "plati po restarte", 1500);
          else sprava("ULOZENE", "", 800);
        }
        upr = nast;
        menuRezim = 1;
      }
      break;
  }

  if (spravaDo && t < spravaDo) {
    if (prekresli || t - poslednyLCD >= 500) { riadok(0, spravaR0); riadok(1, spravaR1); poslednyLCD = t; }
    return;
  }
  spravaDo = 0;
  if (prekresli || t - poslednyLCD >= (nocnyRezim ? 2000UL : 500UL)) {
    poslednyLCD = t;
    if (menuRezim == 0) kresliObrazovku(); else kresliMenu();
  }
}
