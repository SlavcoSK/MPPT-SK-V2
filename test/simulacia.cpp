// ============================================================================
//  Simulácia logiky nabíjania MPPT_SK_V2 na PC (bez hardvéru).
//  Používa PRESNE ten istý logika.h ako firmvér. Modeluje panel, menič,
//  batériu (AGM / LiFePO4) a šum snímačov; kontroluje fázy, napätia, prúdy,
//  účinnosť MPPT a ochranu pri odpojení batérie.
//  Preklad:  python -m ziglang c++ -O2 -std=c++17 simulacia.cpp -o simulacia.exe
// ============================================================================
#include <cstdio>
#include <cmath>
#include <random>
#include <vector>
#include <string>
#include <functional>
#include "../MPPT_SK_V2/logika.h"

static std::mt19937 rng(12345);
static float sum(float sigma) { std::normal_distribution<float> d(0, sigma); return d(rng); }

// ---------------------------------------------------------------- panel
struct Panel {
  float isc, voc, a;             // a = „tvrdosť“ kolena
  float prud(float v, float g) const {           // g = ožiarenie 0..1
    if (g <= 0) return 0;
    float vocG = voc + a * logf(fmaxf(g, 1e-3f)); // Voc mierne klesá pri slabom svetle
    float i = isc * g * (1.0f - expf((v - vocG) / a));
    return i > 0 ? i : 0;
  }
  float vocG(float g) const { return g <= 0 ? 0 : voc + a * logf(fmaxf(g, 1e-3f)); }
  float pmax(float g) const {    // skutočné MPP (numericky)
    float best = 0;
    for (float v = 0; v < voc; v += 0.01f) best = fmaxf(best, v * prud(v, g));
    return best;
  }
};

// ---------------------------------------------------------------- batéria
struct Bateria {
  bool lifepo; float ah; float soc; int nas; bool pripojena = true;
  float ocv() const {
    if (!lifepo) return nas * (11.9f + 0.9f * soc);
    float v = 12.8f + 0.5f * soc + (soc > 0.95f ? 1.4f * (soc - 0.95f) / 0.05f : 0.0f);
    return nas * v;
  }
  // vnútorný odpor: pri nabíjaní rastie ku koncu (plynovanie / koleno), pri vybíjaní malý
  float r(float ib = 1) const {
    if (ib <= 0) return nas * (lifepo ? 0.01f : 0.02f);
    if (!lifepo) return nas * (0.02f + 3.0f * expf(15.0f * (soc - 1.0f)));
    return nas * (0.01f + 1.0f * expf(40.0f * (soc - 1.0f)));
  }
};

// ---------------------------------------------------------------- simulácia jedného scenára
struct Vysledok { float vMax = 0, iMax = 0, eZobrata = 0, eMozna = 0, socKoniec = 0; int oov = 0; std::string fazy; float casOOV = -1; float tPrepatie = 0; };

struct Scenar {
  const char* nazov;
  Panel panel; Bateria bat; Nastavenia n;
  float trvanieS;
  std::function<float(float)> ziarenie;     // g(t)
  float zataz = 0;                          // odber zo batérie (A)
  float odpojBatV = -1;                     // čas odpojenia batérie (BMS)
  float sumI = 0.10f;                       // šum snímača prúdu (A, po priemerovaní)
};

Vysledok simuluj(Scenar sc, bool vypis) {
  Vysledok vy;
  const float dt = 0.010f;                  // 10 ms slučka (ADS1015)
  const int pwmMax = 2047, pwmMaxObm = (int)(0.97f * 2047);
  Nastavenia& n = sc.n; skontrolujNastavenia(n);
  float nas = (float)sc.bat.nas;
  StavAutomat a; startAutomatu(a, n);
  MpptStav m;
  int pwm = 0; bool buck = false, rec = true, slnko = false, oov = false;
  float dobreOd = 0, zleOd = 0, oovCas = 0;
  float vBatF = sc.bat.ocv(), iOutF = 0, iRychly = 0;
  float vin = 0, vb = sc.bat.ocv(), iin = 0, iout = 0;
  float tRutina = 0; Faza poslednaFaza = a.faza;
  char buf[160];
  snprintf(buf, sizeof buf, "0h:%s", nazovFazy(a.faza)); vy.fazy = buf;

  for (float t = 0; t < sc.trvanieS; t += dt) {
    float g = sc.ziarenie(t);
    bool pripojena = !(sc.odpojBatV >= 0 && t >= sc.odpojBatV);
    // ---- fyzika: menič s danou striedou
    float d = buck ? (float)pwm / pwmMax : 0.0f;
    float vocG = sc.panel.vocG(g);
    if (pripojena) {
      // pracovný bod: d·Vin = OCV + R·(Ipv(Vin)·η/d − záťaž), riešené bisekciou (monotónne vo Vin)
      float ocv = sc.bat.ocv(), rb = sc.bat.r();
      auto f = [&](float v) { return d * v - (ocv + rb * (sc.panel.prud(v, g) * 0.96f / d - sc.zataz)); };
      if (buck && d > 0.01f && vocG > 0 && f(vocG) > 0) {
        float lo = 0, hi = vocG;
        for (int k = 0; k < 40; k++) { float mid = 0.5f * (lo + hi); if (f(mid) > 0) hi = mid; else lo = mid; }
        vin = 0.5f * (lo + hi);
        iin = sc.panel.prud(vin, g);
      } else { vin = vocG; iin = 0; }
      iout = (d > 0.01f && buck) ? iin * 0.96f / d : 0;
      float ib = iout - sc.zataz;
      sc.bat.soc += ib * dt / (sc.bat.ah * 3600.0f) * (ib > 0 ? 0.95f : 1.0f);
      if (sc.bat.soc < 0) sc.bat.soc = 0;
      if (sc.bat.soc > 1) sc.bat.soc = 1;
      vb = sc.bat.ocv() + ib * sc.bat.r(ib);
    } else {
      // batéria odpojená: výstupný kondenzátor sa nabije na d·Vin (bez záťaže)
      if (buck && d > 0.01f) { vin = vocG; vb = d * vin; }   // bez záťaže dá synchrónny menič hneď d·Voc
      else { vin = vocG; vb *= 0.999f; }
      if (vb > hranicaOOV(sc.n, 25, false, (float)sc.bat.nas) + 0.5f) vy.tPrepatie += dt;
      iin = 0; iout = 0;
    }
    vy.vMax = fmaxf(vy.vMax, vb);
    vy.iMax = fmaxf(vy.iMax, iout);
    vy.eZobrata += vin * iin * dt / 3600.0f;

    // ---- merania (so šumom), ako Read_Sensors
    float mVin = vin + sum(0.03f), mVout = vb + sum(0.02f);
    float mIin = buck ? fmaxf(0.0f, iin + sum(sc.sumI)) : 0.0f;
    float mPin = mVin * mIin;
    float mIout = mVout > 1 ? mPin / mVout : 0;
    iRychly = 0.8f * iRychly + 0.2f * mIout;

    // ---- ochrany (ako 3_Ochrany)
    bool dobre = mVin > mVout + 1.5f, zle = mVin < mVout + 0.6f;
    if (!dobre) dobreOd = t;
    if (!zle) zleOd = t;
    if (!slnko && t - dobreOd >= 3.0f) slnko = true;
    if (slnko && t - zleOd >= 1.0f) slnko = false;
    static int oovPocet; if (t == 0) oovPocet = 0;
    float hr = hranicaOOV(n, 25, false, nas);
    if (mVout > hr) { if (++oovPocet >= 3 && !oov) { oov = true; oovCas = t; vy.oov++; if (vy.casOOV < 0) vy.casOOV = t; } } else oovPocet = 0;
    if (oov && t - oovCas > 10.0f && vBatF < cielPreFazu(a, n, 25, false, nas)) oov = false;
    bool bnc = mVout < 9.0f;
    bool mozne = slnko && !oov && !bnc;

    // ---- regulácia (ako 4_Nabijanie)
    if (!mozne || a.faza == FAZA_POKOJ) { buck = false; pwm = 0; rec = true; mpptReset(m); }
    else {
      if (rec) { rec = false; pwm = predikcnePWM(mVin, mVout, pwmMax, pwmMaxObm); mpptReset(m); m.pPrev = 0; m.smer = 1; }
      VstupRegulacia r{mVin, mVout, iRychly, mPin, cielPreFazu(a, n, 25, false, nas), n.iNab, nas};
      pwm = regulacnyKrok(pwm, r, m);
      int ppwm = predikcnePWM(mVin, mVout, pwmMax, pwmMaxObm);
      if (pwm < ppwm) pwm = ppwm;
      if (pwm > pwmMaxObm) pwm = pwmMaxObm;
      buck = true;
    }

    // ---- rutina 250 ms (ako 5_System)
    tRutina += dt;
    if (tRutina >= 0.25f) {
      vBatF = 0.75f * vBatF + 0.25f * mVout;
      iOutF = 0.90f * iOutF + 0.10f * mIout;
      VstupAutomat in{vBatF, iOutF, slnko, mozne, 25, false};
      krokAutomatu(a, n, in, nas, tRutina);
      // dostupná energia (MPP) – len keď nie je obmedzené napätím/prúdom (BULK a prúd pod limitom)
      tRutina = 0;
      if (a.faza != poslednaFaza) {
        snprintf(buf, sizeof buf, " → %.2fh:%s(%.2fV,%.2fA,SOC%.0f%%)", t / 3600, nazovFazy(a.faza), vBatF, iOutF, sc.bat.soc * 100);
        vy.fazy += buf; poslednaFaza = a.faza;
      }
    }
    if (a.faza == FAZA_BULK && slnko && iout < n.iNab * 0.9f) {
      static float pm = 0; static float tPm = -1;
      if (t - tPm > 5.0f) { pm = sc.panel.pmax(g); tPm = t; }
      vy.eMozna += pm * dt / 3600.0f;
    }
  }
  vy.socKoniec = sc.bat.soc;
  return vy;
}

// MPPT účinnosť: v BULK pod prúdovým limitom porovná odobratý výkon s MPP
float mpptUcinnost(Scenar sc, float g) {
  // krátka simulácia pri stálom svetle, batéria nízko (BULK), prúd neobmedzený
  sc.trvanieS = 120; sc.ziarenie = [g](float) { return g; };
  sc.n.iNab = 30;
  Vysledok v = simuluj(sc, false);
  // posledných 60 s: odhad cez celkovú energiu – zjednodušene celé okno bez prvých 5 s
  float pm = sc.panel.pmax(g);
  return v.eZobrata / (pm * (sc.trvanieS - 3.0f) / 3600.0f);
}

int chyby = 0;
void over(bool podmienka, const char* text) {
  printf("   [%s] %s\n", podmienka ? " OK " : "CHYBA", text);
  if (!podmienka) chyby++;
}

int main() {
  Panel p100{6.0f, 21.6f, 1.15f};     // ~100 W, 36 článkov
  Panel p10{0.62f, 21.6f, 1.15f};     // ~10 W
  Panel p200x2{6.0f, 43.2f, 2.3f};    // 2×100 W v sérii (pre 24 V)
  printf("Panel 100 W: Pmax %.1f W, 10 W: %.1f W, 2x100 W: %.1f W\n", p100.pmax(1), p10.pmax(1), p200x2.pmax(1));

  auto slnkoDen = [](float t) { float h = fmodf(t / 3600.0f, 24.0f); return (h > 6 && h < 18) ? sinf((h - 6) / 12 * 3.14159f) : 0.0f; };

  // 1) AGM 12 V, Slavkovo nastavenie, 100 W, celý deň
  {
    Scenar s{"AGM 12V 50Ah, 100W, 5A, slnečný deň"}; s.panel = p100; s.bat = {false, 50, 0.5f, 1};
    predvoleneNastavenia(s.n); s.n.systemV = 12;
    s.trvanieS = 36 * 3600; s.ziarenie = slnkoDen;
    Vysledok v = simuluj(s, true);
    printf("\n1) %s\n   fázy: %s\n   max %.2f V, max %.2f A, SOC %.0f %%\n", s.nazov, v.fazy.c_str(), v.vMax, v.iMax, v.socKoniec * 100);
    over(v.vMax < 14.5f + 0.15f, "napätie neprekročí absorpčné 14,5 V (+ šum)");
    over(v.iMax < 5.0f * 1.15f, "prúd neprekročí 5 A (+15 % šum)");
    over(v.fazy.find("ABSORPCIA") != std::string::npos && v.fazy.find("FLOAT") != std::string::npos, "prejde BULK → ABSORPCIA → FLOAT");
    over(v.oov == 0, "ochrana prepätia nezasiahla zbytočne");
    over(v.socKoniec > 0.97f, "batéria nabitá");
  }
  // 2) AGM s mrakmi – fáza sa nesmie resetovať
  {
    Scenar s{"AGM 12V, 100W, mraky každých 15 min na 3 min"}; s.panel = p100; s.bat = {false, 50, 0.6f, 1};
    predvoleneNastavenia(s.n); s.n.systemV = 12;
    s.trvanieS = 10 * 3600;
    s.ziarenie = [](float t) { return fmodf(t, 900) < 180 ? 0.03f : 0.8f; };
    Vysledok v = simuluj(s, true);
    printf("\n2) %s\n   fázy: %s\n", s.nazov, v.fazy.c_str());
    size_t bulkov = 0, pos = 0; while ((pos = v.fazy.find("BULK", pos)) != std::string::npos) { bulkov++; pos++; }
    over(bulkov == 1, "mrak nevrátil nabíjanie do BULK (fáza pokračuje)");
    over(v.fazy.find("FLOAT") != std::string::npos, "napriek mrakom dosiahne FLOAT");
  }
  // 3) LiFePO4 12 V 100 Ah, 15 A
  {
    Scenar s{"LiFePO4 12V 100Ah, 2x100W paralelne, 15A"}; s.panel = {12.0f, 21.6f, 1.15f}; s.bat = {true, 100, 0.3f, 1};
    predvoleneNastavenia(s.n); nacitajOdporucane(s.n, BAT_LIFEPO4); s.n.systemV = 12; s.n.iNab = 15; s.n.iKoniec = 2;
    s.trvanieS = 30 * 3600; s.ziarenie = slnkoDen;
    Vysledok v = simuluj(s, true);
    printf("\n3) %s\n   fázy: %s\n   max %.2f V, max %.2f A, SOC %.0f %%\n", s.nazov, v.fazy.c_str(), v.vMax, v.iMax, v.socKoniec * 100);
    over(v.vMax < 14.0f + 0.15f, "napätie neprekročí 14,0 V (3,50 V/čl.)");
    over(v.vMax < 14.6f, "nikdy nad 14,6 V (3,65 V/čl.)");
    over(v.iMax < 15.0f * 1.15f, "prúd neprekročí 15 A");
    over(v.fazy.find("FLOAT") != std::string::npos, "po nabití prejde na float 13,5 V (len drží)");
  }
  // 4) LiFePO4 bez floatu, so záťažou – nabité → stop, pokles → znova nabíjať
  {
    Scenar s{"LiFePO4 bez floatu, záťaž 3 A"}; s.panel = {12.0f, 21.6f, 1.15f}; s.bat = {true, 20, 0.5f, 1};
    predvoleneNastavenia(s.n); nacitajOdporucane(s.n, BAT_LIFEPO4); s.n.systemV = 12; s.n.iNab = 10; s.n.iKoniec = 1; s.n.floatZap = 0;
    s.zataz = 3.0f; s.trvanieS = 14 * 3600; s.ziarenie = [](float) { return 1.0f; };
    Vysledok v = simuluj(s, true);
    printf("\n4) %s\n   fázy: %s\n   max %.2f V\n", s.nazov, v.fazy.c_str(), v.vMax);
    over(v.fazy.find("NABITA") != std::string::npos, "po nabití menič stojí (NABITA)");
    over(v.fazy.find("NABITA") != std::string::npos && v.fazy.find("BULK", v.fazy.find("NABITA")) != std::string::npos, "po poklese pod 13,2 V znova nabíja");
    over(v.vMax < 14.15f, "napätie neprekročí 14,0 V");
  }
  // 5) 24 V AGM
  {
    Scenar s{"AGM 24V 100Ah, 2x100W v sérii, 10A"}; s.panel = p200x2; s.bat = {false, 100, 0.5f, 2};
    predvoleneNastavenia(s.n); s.n.systemV = 24; s.n.iNab = 10;
    s.trvanieS = 36 * 3600; s.ziarenie = slnkoDen;
    Vysledok v = simuluj(s, true);
    printf("\n5) %s\n   fázy: %s\n   max %.2f V, max %.2f A\n", s.nazov, v.fazy.c_str(), v.vMax, v.iMax);
    over(v.vMax < 29.0f + 0.2f, "napätie neprekročí 29,0 V");
    over(v.fazy.find("FLOAT") != std::string::npos, "dosiahne FLOAT");
  }
  // 6) odpojenie batérie (BMS) počas nabíjania – a) pri prúdovom limite 5 A, b) pri plnom výkone MPP
  for (int var = 0; var < 2; var++) {
    Scenar s{var ? "AGM 12V 200Ah, 100W bez limitu, batéria sa odpojí" : "AGM 12V 50Ah, 5A, batéria sa odpojí"};
    s.panel = p100; s.bat = {false, var ? 200.0f : 50.0f, 0.3f, 1};
    predvoleneNastavenia(s.n); s.n.systemV = 12; if (var) s.n.iNab = 30;
    s.trvanieS = 1200; s.ziarenie = [](float) { return 1.0f; }; s.odpojBatV = 600;
    Vysledok v = simuluj(s, true);
    printf("\n6%c) %s\n   ochrana OOV: %d×, max %.2f V, nad hranicou OOV+0,5 V spolu %.2f s\n", 'a' + var, s.nazov, v.oov, v.vMax, v.tPrepatie);
    over(v.tPrepatie < 0.3f, "prepätie na výstupe spolu kratšie ako 0,3 s");
    over(v.vMax < 16.5f, "výstup nevyskočí nad 16,5 V");
  }
  // 7) MPPT účinnosť – veľký aj malý panel
  {
    Scenar s{"MPPT"}; s.bat = {false, 200, 0.3f, 1}; predvoleneNastavenia(s.n); s.n.systemV = 12;
    printf("\n7) Účinnosť MPPT (odobratý / max. výkon panelu, šum prúdu 0,1 A):\n");
    float u;
    s.panel = p100; u = mpptUcinnost(s, 1.0f);  printf("   100 W plné slnko: %.1f %%\n", u * 100); over(u > 0.95f, "100 W plné slnko > 95 %");
    s.panel = p100; u = mpptUcinnost(s, 0.2f);  printf("   100 W 20 %% slnka: %.1f %%\n", u * 100); over(u > 0.90f, "100 W slabé slnko > 90 %");
    s.panel = p10;  u = mpptUcinnost(s, 1.0f);  printf("   10 W plné slnko: %.1f %%\n", u * 100); over(u > 0.85f, "10 W panel > 85 %");
  }
  // 8) noc → ráno, olovo plné ráno → krátka absorpcia
  {
    Scenar s{"AGM 3 dni so záťažou 0,3 A"}; s.panel = p100; s.bat = {false, 50, 0.7f, 1};
    predvoleneNastavenia(s.n); s.n.systemV = 12; s.zataz = 0.3f;
    s.trvanieS = 3 * 24 * 3600; s.ziarenie = slnkoDen;
    Vysledok v = simuluj(s, true);
    printf("\n8) %s\n   fázy: %s\n   max %.2f V, SOC %.0f %%\n", s.nazov, v.fazy.c_str(), v.vMax, v.socKoniec * 100);
    over(v.socKoniec > 0.95f, "batéria udržiavaná nabitá");
    over(v.vMax < 14.65f, "bez prebíjania");
  }

  printf("\n=== %s: %d chýb ===\n", chyby ? "NEÚSPECH" : "VŠETKO OK", chyby);
  return chyby ? 1 : 0;
}
