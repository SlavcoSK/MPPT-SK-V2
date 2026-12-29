// ============================================================================
//  3_Ochrany – ochrana proti spätnému prúdu, detekcia slnka, chyby
//  Ochrany pracujú so SKUTOČNÝMI nameranými hodnotami (žiadne zahadzovanie
//  „podozrivých“ hodnôt – to bola chyba V1.2, kvôli ktorej ochrany nezasiahli).
// ============================================================================

void backflowControl() {
  // FUGU: vstupný MOSFET zopnúť len keď je PV napätie vyššie ako batéria + 1 V
  bypassEnable = (voltageInput > voltageOutput + 1.0f);
  digitalWrite(backflow_MOSFET, bypassEnable);
}

// Je dosť slnka? Hysterézia: zapne pri Vin > Vbat + 1,5 V trvalo 3 s,
// vypne pri Vin < Vbat + 0,6 V trvalo 1 s.
void detekciaSlnka() {
  static unsigned long dobreOd = 0, zleOd = 0;
  unsigned long t = millis();
  bool dobre = voltageInput > voltageOutput + 1.5f;
  bool zle   = voltageInput < voltageOutput + 0.6f;
  if (!dobre) dobreOd = t;
  if (!zle)   zleOd = t;
  if (!slnko && t - dobreOd >= 3000) slnko = true;
  if (slnko  && t - zleOd  >= 1000) slnko = false;
}

void Device_Protection() {
  backflowControl();
  detekciaSlnka();

  // prehriatie chladiča (hysterézia 10 °C)
  if (teplotaChladic > nast.maxTepl) OTE = 1;
  else if (teplotaChladic < nast.maxTepl - 10) OTE = 0;

  IOC = currentInput > currentInAbsolute;
  OOC = iOutRychly > currentOutAbsolute;
  IOV = voltageInput > vInMax;
  FLV = (voltageInput < vSystemMin && voltageOutput < vSystemMin);
  BNC = voltageOutput < vBatNiet;

  // prepätie na výstupe – 3 merania po sebe nad hranicou → vypnúť a čakať aspoň 10 s
  static int oovPocet = 0;
  static unsigned long oovCas = 0;
  if (systemUrceny) {
    float hranica = hranicaOOV(nast, teplotaBaterie, teplotaBaterieOk, nasobok);
    if (voltageOutput > hranica) {
      if (++oovPocet >= 3 && !OOV) {
        OOV = 1; oovCas = millis();
        Serial.printf("> OCHRANA: prepätie výstupu %.2f V > %.2f V – menič vypnutý\n", voltageOutput, hranica);
      }
    } else {
      oovPocet = 0;
    }
    if (OOV && millis() - oovCas > 10000 &&
        vBatF < cielPreFazu(automat, nast, teplotaBaterie, teplotaBaterieOk, nasobok)) {
      OOV = 0;
    }
  }

  // teplota batérie mimo povoleného rozsahu (LiFePO4 pod 0 °C!)
  TBL = !teplotaBateriePovoli(nast, teplotaBaterie, teplotaBaterieOk);

  ERR = 0;
  if (OTE) ERR++;
  if (IOC) ERR++;
  if (OOC) ERR++;
  if (IOV) ERR++;
  if (OOV) ERR++;
  if (FLV) ERR++;
  if (BNC) ERR++;
  if (ADE) ERR++;
  if (SYV) ERR++;
#if TEPLOMER_CHLADICA_POVINNY
  if (TSE) ERR++;
#endif
}

// Môže menič vôbec bežať? (bez ohľadu na fázu)
bool nabijanieMozne() {
  return slnko && ERR == 0 && systemUrceny && !TBL;
}

// Krátky text prvej aktívnej chyby (max 10 znakov, pre LCD), alebo "" ak nie je.
const char* textChyby() {
  if (ADE) return "ADC";
  if (FLV) return "LEN USB";
  if (IOV) return "VSTUP>80V";
  if (OOV) return "PREPATIE";
  if (OTE) return "PREHRIATIE";
#if TEPLOMER_CHLADICA_POVINNY
  if (TSE) return "TEPLOMER";
#endif
  if (IOC) return "NADPRUD IN";
  if (OOC) return "NADPRUD";
  if (SYV) return "NAPATIE?";
  if (BNC) return "BEZ BATER.";
  return "";
}

// Dlhý popis stavu (pre sériovú linku a web).
String popisStavu() {
  const char* ch = textChyby();
  if (ch[0]) {
    String s = "CHYBA: ";
    if (ADE) s += "prevodník ADC neodpovedá; ";
    if (FLV) s += "napájanie len z USB; ";
    if (IOV) s += "vstupné napätie nad 80 V; ";
    if (OOV) s += "prepätie na výstupe; ";
    if (OTE) s += "prehriatie chladiča; ";
    if (TSE) s += "chyba teplomera chladiča; ";
    if (IOC) s += "nadprúd na vstupe; ";
    if (OOC) s += "nadprúd na výstupe; ";
    if (SYV) s += "nepodporované napätie batérie (len 12/24 V); ";
    if (BNC) s += "batéria nepripojená; ";
    return s;
  }
  if (!systemUrceny) return "Určujem napätie systému…";
  if (TBL) return "Teplota batérie mimo rozsahu – nabíjanie zablokované";
  if (nocnyRezim) return "Noc – úsporný režim";
  if (!slnko) return "Čakám na slnko";
  return String("Nabíjanie: ") + nazovFazy(automat.faza);
}
