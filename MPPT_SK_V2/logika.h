// ============================================================================
//  logika.h – jadro nabíjania (bez závislosti na Arduine)
//  MPPT_SK_V2 – Slavkova MPPT regulácia na HW PROJECT FUGU (TechBuilder)
//
//  Tento súbor sa používa vo firmvéri AJ v testovacej simulácii na PC
//  (test\simulacia.cpp), preto v ňom nesmie byť nič z Arduina.
//
//  Všetky napätia v nastaveniach sú uložené „na 12 V“ (6 olovených článkov
//  alebo 4 články LiFePO4). Skutočné napätie = hodnota × nasobok,
//  nasobok = 1 pre 12 V systém, 2 pre 24 V systém.
// ============================================================================
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <math.h>
#include <string.h>

// ---------------------------------------------------------------- typy
enum TypBaterie : uint8_t { BAT_OLOVO = 0, BAT_AGM = 1, BAT_GEL = 2, BAT_LIFEPO4 = 3, BAT_POCET = 4 };

enum Faza : uint8_t {
  FAZA_BULK      = 0,   // plný prúd / MPPT, kým napätie nedosiahne absorpčné
  FAZA_ABSORPCIA = 1,   // konštantné absorpčné napätie, kým neklesne prúd alebo neuplynie čas
  FAZA_FLOAT     = 2,   // konštantné udržiavacie napätie
  FAZA_POKOJ     = 3    // nabité, menič stojí (LiFePO4 s vypnutým floatom)
};

struct ProfilBaterie {          // odporúčané hodnoty a povolené rozsahy, všetko na 12 V
  const char* nazov;            // na LCD max 8 znakov
  float vAbs, vFloat, vRebulk, vMin;
  float vAbsMin, vAbsMax;       // povolený rozsah absorpčného napätia
  float vFloatMin, vFloatMax;   // povolený rozsah udržiavacieho napätia
  uint16_t absMaxMin;           // odporúčaný max. čas absorpcie (minúty)
  bool  floatZap;               // odporúčané: float zapnutý
  float tKompV;                 // teplotná kompenzácia V/°C na 12 V (0 = žiadna)
  int8_t tNabMin, tNabMax;      // povolená teplota BATÉRIE pri nabíjaní (°C)
  float ovMarza;                // ochrana OOV: o koľko V (na 12 V) nad cieľom vypnúť
  float vOchranaMax;            // ochrana OOV: absolútne maximum (na 12 V)
};

// Odporúčané hodnoty (12 V; pri 24 V sa násobia 2):
//  - olovo mokré: 2,40 / 2,25 V/čl., kompenzácia −3 mV/°C/čl.
//  - AGM: Slavkovo nastavenie 14,5 / 13,8 / min 12,0 V
//  - GEL: 2,37 / 2,30 V/čl.
//  - LiFePO4 (4 čl.): 3,50 V/čl. absorpcia, 3,375 V/čl. float (len drží, nenabíja),
//    opätovné nabíjanie pod 3,30 V/čl., BEZ teplotnej kompenzácie,
//    nenabíjať pod 0 °C a nad 45 °C (len ak je teplomer na batérii).
static const ProfilBaterie PROFILY[BAT_POCET] = {
  //  nazov      vAbs   vFloat vRebul vMin   absMin absMax flMin  flMax  min  float  komp    tMin tMax  ovM  ovMax
  { "OLOVO",    14.40f, 13.50f, 12.60f, 11.80f, 13.80f, 15.00f, 13.00f, 14.00f, 120, true, -0.018f, -20, 50, 0.8f, 15.8f },
  { "AGM",      14.50f, 13.80f, 12.60f, 12.00f, 13.80f, 15.00f, 13.00f, 14.00f, 120, true, -0.018f, -20, 50, 0.8f, 15.8f },
  { "GEL",      14.20f, 13.80f, 12.60f, 11.80f, 13.80f, 14.40f, 13.00f, 14.00f, 120, true, -0.018f, -20, 50, 0.8f, 15.4f },
  { "LIFEPO4",  14.00f, 13.50f, 13.20f, 12.00f, 13.60f, 14.60f, 13.20f, 13.80f,  30, true,  0.000f,   0, 45, 0.6f, 14.8f },
};

// ---------------------------------------------------------------- nastavenia (ukladajú sa do EEPROM)
static const uint32_t NAST_MAGIC  = 0x3253504DUL;   // "MPS2"
static const uint16_t NAST_VERZIA = 1;

struct Nastavenia {
  uint32_t magic;
  uint16_t verzia;
  uint8_t  typ;            // TypBaterie
  uint8_t  systemV;        // 0 = automaticky, 12, 24
  float    vAbs, vFloat, vRebulk, vMin;   // na 12 V
  float    iNab;           // max. nabíjací prúd (A, výstup)
  float    iKoniec;        // koncový prúd absorpcie (A)
  uint16_t absMaxMin;      // max. čas absorpcie (min)
  uint8_t  floatZap;       // 1 = float, 0 = po nabití menič stojí
  uint8_t  ventTepl;       // ventilátor zapne pri (°C, chladič)
  uint8_t  maxTepl;        // vypnutie pri prehriatí (°C, chladič)
  uint8_t  wifiRezim;      // 0 vyp, 1 stále, 2 len cez deň
  uint8_t  podsvietenie;   // 0 stále, 1 30 s, 2 5 min
  uint8_t  serialRezim;    // 0 vyp, 1 prehľad 1×/s, 2 CSV 4×/s
  uint8_t  adcTyp;         // 0 automaticky, 1 ADS1015, 2 ADS1115
  uint8_t  rezerva[8];
  uint32_t crc;
};

static const float I_NAB_MIN = 0.5f, I_NAB_MAX = 30.0f;     // FUGU HW: vstup max 31 A
static const float I_KON_MIN = 0.1f, I_KON_MAX = 10.0f;

inline uint32_t crc32Nastavenia(const Nastavenia& n) {
  const uint8_t* p = (const uint8_t*)&n;
  size_t dlzka = offsetof(Nastavenia, crc);
  uint32_t c = 0xFFFFFFFFUL;
  for (size_t i = 0; i < dlzka; i++) {
    c ^= p[i];
    for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320UL & (0UL - (c & 1UL)));
  }
  return ~c;
}

inline float obmedz(float x, float lo, float hi) { return x < lo ? lo : (x > hi ? hi : x); }

// Načíta odporúčané napätia a časy pre daný typ (prúdy a ostatné nechá).
inline void nacitajOdporucane(Nastavenia& n, uint8_t typ) {
  if (typ >= BAT_POCET) typ = BAT_AGM;
  const ProfilBaterie& p = PROFILY[typ];
  n.typ = typ;
  n.vAbs = p.vAbs; n.vFloat = p.vFloat; n.vRebulk = p.vRebulk; n.vMin = p.vMin;
  n.absMaxMin = p.absMaxMin;
  n.floatZap = p.floatZap ? 1 : 0;
}

// Továrenské nastavenie = Slavkova testovacia zostava: AGM 12 V, 14,5/13,8/12,0 V, 5 A.
inline void predvoleneNastavenia(Nastavenia& n) {
  memset(&n, 0, sizeof(n));
  n.magic = NAST_MAGIC; n.verzia = NAST_VERZIA;
  n.systemV = 0;                      // automaticky podľa batérie
  nacitajOdporucane(n, BAT_AGM);
  n.iNab = 5.0f; n.iKoniec = 0.5f;
  n.ventTepl = 60; n.maxTepl = 90;    // ako FUGU
  n.wifiRezim = 2;                    // WiFi len cez deň (v noci šetrí batériu)
  n.podsvietenie = 2;                 // 5 min
  n.serialRezim = 1;
  n.adcTyp = 0;
  n.crc = crc32Nastavenia(n);
}

// Skontroluje a obmedzí všetky hodnoty na bezpečné rozsahy. Vráti true, ak niečo opravila.
inline bool skontrolujNastavenia(Nastavenia& n) {
  Nastavenia povodne = n;
  if (n.typ >= BAT_POCET) n.typ = BAT_AGM;
  const ProfilBaterie& p = PROFILY[n.typ];
  if (!(n.systemV == 0 || n.systemV == 12 || n.systemV == 24)) n.systemV = 0;
  if (isnan(n.vAbs))    n.vAbs = p.vAbs;
  if (isnan(n.vFloat))  n.vFloat = p.vFloat;
  if (isnan(n.vRebulk)) n.vRebulk = p.vRebulk;
  if (isnan(n.vMin))    n.vMin = p.vMin;
  if (isnan(n.iNab))    n.iNab = 5.0f;
  if (isnan(n.iKoniec)) n.iKoniec = 0.5f;
  n.vAbs    = obmedz(n.vAbs,   p.vAbsMin,   p.vAbsMax);
  n.vFloat  = obmedz(n.vFloat, p.vFloatMin, p.vFloatMax);
  if (n.vFloat > n.vAbs) n.vFloat = n.vAbs;
  n.vRebulk = obmedz(n.vRebulk, 11.0f, n.vFloat - 0.2f);
  n.vMin    = obmedz(n.vMin, 10.0f, n.vRebulk - 0.2f);
  n.iNab    = obmedz(n.iNab, I_NAB_MIN, I_NAB_MAX);
  n.iKoniec = obmedz(n.iKoniec, I_KON_MIN, I_KON_MAX);
  if (n.iKoniec > n.iNab * 0.5f) n.iKoniec = n.iNab * 0.5f;
  if (n.absMaxMin < 10) n.absMaxMin = 10;
  if (n.absMaxMin > 480) n.absMaxMin = 480;
  n.floatZap = n.floatZap ? 1 : 0;
  if (n.ventTepl < 30 || n.ventTepl > 80) n.ventTepl = 60;
  if (n.maxTepl < 50 || n.maxTepl > 100) n.maxTepl = 90;
  if (n.maxTepl <= n.ventTepl + 5) n.maxTepl = n.ventTepl + 10;
  if (n.wifiRezim > 2) n.wifiRezim = 2;
  if (n.podsvietenie > 2) n.podsvietenie = 2;
  if (n.serialRezim > 2) n.serialRezim = 1;
  if (n.adcTyp > 2) n.adcTyp = 0;
  n.magic = NAST_MAGIC; n.verzia = NAST_VERZIA;
  n.crc = crc32Nastavenia(n);
  return memcmp(&povodne, &n, sizeof(n)) != 0;
}

// ---------------------------------------------------------------- cieľové napätie
// Teplotná kompenzácia len z teplomera NA BATÉRII (nie z chladiča!), obmedzená na 0–50 °C.
inline float kompenzacia(const Nastavenia& n, float tBat, bool tBatOk, float nas) {
  const ProfilBaterie& p = PROFILY[n.typ];
  if (!tBatOk || p.tKompV == 0.0f) return 0.0f;
  float t = obmedz(tBat, 0.0f, 50.0f);
  return p.tKompV * (t - 25.0f) * nas;
}

inline float cielAbsorpcia(const Nastavenia& n, float tBat, bool tBatOk, float nas) {
  float v = n.vAbs * nas + kompenzacia(n, tBat, tBatOk, nas);
  return fminf(v, PROFILY[n.typ].vAbsMax * nas);   // kompenzácia nikdy nad max. profilu
}
inline float cielFloat(const Nastavenia& n, float tBat, bool tBatOk, float nas) {
  float v = n.vFloat * nas + kompenzacia(n, tBat, tBatOk, nas);
  return fminf(v, PROFILY[n.typ].vFloatMax * nas);
}
// Hranica ochrany prepätia na výstupe (OOV).
inline float hranicaOOV(const Nastavenia& n, float tBat, bool tBatOk, float nas) {
  const ProfilBaterie& p = PROFILY[n.typ];
  float v = cielAbsorpcia(n, tBat, tBatOk, nas) + p.ovMarza * nas;
  return fminf(v, p.vOchranaMax * nas);
}
// Je teplota batérie v povolenom rozsahu? (bez teplomera = áno)
inline bool teplotaBateriePovoli(const Nastavenia& n, float tBat, bool tBatOk) {
  if (!tBatOk) return true;
  const ProfilBaterie& p = PROFILY[n.typ];
  return tBat >= p.tNabMin && tBat <= p.tNabMax;
}

// ---------------------------------------------------------------- stavový automat fáz
struct VstupAutomat {
  float vBat;      // filtrované napätie batérie (V)
  float iBat;      // filtrovaný nabíjací prúd (A)
  bool  slnko;     // PV má dosť napätia na nabíjanie
  bool  nabija;    // menič môže bežať (slnko a žiadna chyba ani blokovanie)
  float tBat; bool tBatOk;
};

struct StavAutomat {
  Faza  faza = FAZA_BULK;
  float tAbs = 0;        // čas v absorpcii pri cieľovom napätí (s)
  float tKoniec = 0;     // ako dlho je prúd pod koncovým (s)
  float tRebulk = 0;     // ako dlho je napätie pod hranicou opätovného nabíjania (s)
  float tTma = 0;        // ako dlho nie je slnko (s)
  float absLimitS = 0;   // aktuálny max. čas absorpcie (s)
  bool  noc = false;     // bola noc → ráno sa začína nový cyklus
};

static const float CAS_NOC_S         = 2.0f * 3600.0f;   // 2 h bez slnka = noc
static const float CAS_KONIEC_S      = 120.0f;           // prúd pod koncovým 2 min → koniec absorpcie
static const float CAS_REBULK_S      = 60.0f;            // napätie pod hranicou 1 min → znova nabíjať
static const float RANO_PLNA_12V     = 13.2f;            // olovo: ráno nad 13,2 V = batéria plná → kratšia absorpcia

inline void zacniBulk(StavAutomat& s, const Nastavenia& n) {
  s.faza = FAZA_BULK; s.tAbs = 0; s.tKoniec = 0; s.tRebulk = 0;
  s.absLimitS = n.absMaxMin * 60.0f;
}

inline void startAutomatu(StavAutomat& s, const Nastavenia& n) {
  zacniBulk(s, n); s.tTma = 0; s.noc = false;
}

// Volá sa periodicky (napr. každých 250 ms), dt v sekundách.
inline void krokAutomatu(StavAutomat& s, const Nastavenia& n, const VstupAutomat& in, float nas, float dt) {
  const bool lifepo = (n.typ == BAT_LIFEPO4);

  // --- noc / ráno. Mrak počas dňa fázu NEMENÍ (časovače len stoja).
  if (!in.slnko) {
    s.tTma += dt;
    if (s.tTma >= CAS_NOC_S) s.noc = true;
    return;
  }
  s.tTma = 0;
  if (s.noc) {                                  // prvé slnko po noci
    s.noc = false;
    zacniBulk(s, n);
    if (lifepo) {
      // LiFePO4: nabíjať len ak je napätie pod hranicou, inak len držať float
      if (in.vBat >= n.vRebulk * nas) { s.faza = n.floatZap ? FAZA_FLOAT : FAZA_POKOJ; }
    } else if (in.vBat > RANO_PLNA_12V * nas) {
      s.absLimitS = n.absMaxMin * 60.0f / 4.0f;  // olovo ráno plné → len štvrtinová absorpcia
    }
    return;
  }
  if (!in.nabija) return;                       // chyba/blokovanie: časovače stoja

  const float vAbs = cielAbsorpcia(n, in.tBat, in.tBatOk, nas);

  switch (s.faza) {
    case FAZA_BULK:
      if (in.vBat >= vAbs - 0.05f * nas) { s.faza = FAZA_ABSORPCIA; s.tAbs = 0; s.tKoniec = 0; }
      break;

    case FAZA_ABSORPCIA:
      if (in.vBat >= vAbs - 0.10f * nas) {      // počíta sa len, keď naozaj drží napätie
        s.tAbs += dt;
        if (in.iBat < n.iKoniec) s.tKoniec += dt; else s.tKoniec = 0;
      } else {
        s.tKoniec = 0;                          // slabé slnko – prúd nie je od batérie
      }
      if (s.tKoniec >= CAS_KONIEC_S || s.tAbs >= s.absLimitS) {
        s.faza = n.floatZap ? FAZA_FLOAT : FAZA_POKOJ;
        s.tRebulk = 0;
      }
      break;

    case FAZA_FLOAT:
    case FAZA_POKOJ:
      if (in.vBat < n.vRebulk * nas) s.tRebulk += dt; else s.tRebulk = 0;
      if (s.tRebulk >= CAS_REBULK_S) zacniBulk(s, n);
      break;
  }
}

inline float cielPreFazu(const StavAutomat& s, const Nastavenia& n, float tBat, bool tBatOk, float nas) {
  return (s.faza == FAZA_FLOAT) ? cielFloat(n, tBat, tBatOk, nas) : cielAbsorpcia(n, tBat, tBatOk, nas);
}

inline const char* nazovFazy(Faza f) {
  switch (f) {
    case FAZA_BULK: return "BULK";
    case FAZA_ABSORPCIA: return "ABSORPCIA";
    case FAZA_FLOAT: return "FLOAT";
    case FAZA_POKOJ: return "NABITA";
  }
  return "?";
}

// ---------------------------------------------------------------- regulácia PWM (MPPT + CC + CV)
// Poradie priorít ako vo FUGU: 1. prúdový limit, 2. napäťový limit (CV), 3. MPPT.
// MPPT (Perturb & Observe) sa nevyhodnocuje v každej slučke, ale z priemeru
// MPPT_VZORIEK meraní – šum snímača ACS712 je pri malých paneloch väčší než
// zmena výkonu po jednom kroku PWM.
struct MpptStav {
  float sumP = 0, sumV = 0;
  int   pocet = 0;
  float pPrev = 0;
  int   smer = +1;      // +1 = zvyšovať striedu (viac prúdu z PV), −1 = znižovať
};

struct VstupRegulacia {
  float vIn, vOut, iOut, pIn;   // aktuálne merania
  float ciel;                   // cieľové napätie batérie
  float iLimit;                 // max. nabíjací prúd
  float nas;                    // násobok systému (1 / 2)
};

static const int MPPT_VZORIEK = 8;
static const int MPPT_KROK    = 6;     // ≈0,3 % striedy – zmena výkonu musí byť nad šumom

inline void mpptReset(MpptStav& m) { m.sumP = 0; m.sumV = 0; m.pocet = 0; }

// Vráti novú hodnotu PWM (ešte neobmedzenú – obmedzí ju PWM_Modulation na PPWM..max).
inline int regulacnyKrok(int pwm, const VstupRegulacia& r, MpptStav& m) {
  if (r.iOut > r.iLimit) {                              // 1. prúdový limit (CC)
    pwm -= (r.iOut > r.iLimit * 1.2f) ? 4 : 1;
    mpptReset(m);
  } else if (r.vOut > r.ciel) {                         // 2. napäťový limit (CV)
    float nad = r.vOut - r.ciel;
    pwm -= (nad > 0.3f * r.nas) ? 8 : (nad > 0.1f * r.nas) ? 3 : 1;
    mpptReset(m);
  } else {                                              // 3. MPPT
    m.sumP += r.pIn; m.sumV += r.vIn; m.pocet++;
    if (m.pocet >= MPPT_VZORIEK) {
      float p = m.sumP / m.pocet;
      float dP = p - m.pPrev;
      float pasmo = fmaxf(0.10f, 0.003f * p);           // necitlivosť na šum
      if (dP < -pasmo) m.smer = -m.smer;                // výkon klesol → otoč smer
      // inak pokračuj rovnakým smerom (na vrchole krivky kmitá okolo MPP)
      pwm += m.smer * MPPT_KROK;
      m.pPrev = p;
      mpptReset(m);
    }
  }
  return pwm;
}

// Predikčná spodná hranica PWM (FUGU „Predictive PWM“): strieda tesne pod Vout/Vin.
// Chráni pred spätným prúdom z batérie cez dolný MOSFET synchrónneho meniča.
inline int predikcnePWM(float vIn, float vOut, int pwmMax, int pwmMaxObmedzene) {
  if (vIn <= 0.5f) return pwmMaxObmedzene;   // bez vstupu: hranica navrchu (menič aj tak nebeží)
  float d = 0.995f * vOut / vIn;
  int p = (int)(d * pwmMax);
  if (p < 0) p = 0;
  if (p > pwmMaxObmedzene) p = pwmMaxObmedzene;
  return p;
}

// Odhad stavu nabitia z napätia (len orientačne, pri LiFePO4 veľmi hrubé).
inline int percentaBaterie(const Nastavenia& n, float vBat, float nas) {
  float lo = n.vMin * nas, hi = n.vAbs * nas;
  if (hi <= lo) return 0;
  int p = (int)((vBat - lo) / (hi - lo) * 100.0f);
  return p < 0 ? 0 : (p > 100 ? 100 : p);
}
