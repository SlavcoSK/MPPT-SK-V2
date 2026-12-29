// ============================================================================
//  7_WiFi – prístupový bod (AP) a webová stránka, beží na jadre 0
//  Pripoj sa na WiFi „MPPT-Regulator“ a otvor http://192.168.4.1
//  Funguje bez internetu (karavan, auto). Blynk z FUGU je zrušený –
//  starý server Blynk Legacy už neexistuje.
// ============================================================================

WebServer server(80);
bool wifiBezi = false;

static const char STRANKA_STAV[] PROGMEM = R"HTML(<!DOCTYPE html><html lang="sk"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>MPPT regulátor</title>
<style>body{font-family:sans-serif;margin:12px;max-width:520px}table{border-collapse:collapse;width:100%}
td{padding:5px;border-bottom:1px solid #ddd}td:first-child{color:#555}.v{font-weight:bold;text-align:right}
.st{padding:8px;background:#eef;margin:8px 0;border-radius:6px}a{display:inline-block;margin-top:10px}</style></head>
<body><h2>MPPT regulátor</h2><div class="st" id="stav">…</div><table>
<tr><td>Panel</td><td class="v" id="pv"></td></tr>
<tr><td>Výkon</td><td class="v" id="p"></td></tr>
<tr><td>Batéria</td><td class="v" id="bat"></td></tr>
<tr><td>Typ / cieľ</td><td class="v" id="typ"></td></tr>
<tr><td>Fáza</td><td class="v" id="faza"></td></tr>
<tr><td>Nabitie (odhad)</td><td class="v" id="pct"></td></tr>
<tr><td>Teplota chladič / batéria</td><td class="v" id="t"></td></tr>
<tr><td>Energia dnes / spolu</td><td class="v" id="e"></td></tr>
<tr><td>PWM</td><td class="v" id="pwm"></td></tr></table>
<a href="/nastavenia">Nastavenia</a>
<script>
function f(x,d){return Number(x).toFixed(d)}
async function obnov(){try{const r=await fetch('/api/stav');const s=await r.json();
stav.textContent=s.stav;pv.textContent=f(s.vin,2)+' V  '+f(s.iin,2)+' A';p.textContent=f(s.pin,1)+' W';
bat.textContent=f(s.vout,2)+' V  '+f(s.iout,2)+' A';typ.textContent=s.typ+' '+s.sys+' V / '+f(s.ciel,2)+' V, max '+f(s.ilim,1)+' A';
faza.textContent=s.faza;pct.textContent=s.pct+' %';t.textContent=s.tchl+' °C / '+(s.tbat==null?'--':f(s.tbat,1)+' °C');
e.textContent=f(s.whd,1)+' Wh / '+f(s.wh/1000,3)+' kWh';pwm.textContent=s.pwm+' (min '+s.ppwm+')';}catch(e){stav.textContent='spojenie prerušené'}}
obnov();setInterval(obnov,2000);
</script></body></html>)HTML";

void handleRoot() {
  server.send_P(200, "text/html; charset=utf-8", STRANKA_STAV);
}

void handleStav() {
  Nastavenia n = kopiaNastaveni();
  char buf[700];
  String st = popisStavu();
  st.replace("\"", "'");
  char tbat[12];
  if (teplotaBaterieOk) snprintf(tbat, sizeof(tbat), "%.1f", teplotaBaterie); else strcpy(tbat, "null");
  snprintf(buf, sizeof(buf),
    "{\"stav\":\"%s\",\"vin\":%.3f,\"iin\":%.3f,\"pin\":%.2f,\"vout\":%.3f,\"iout\":%.3f,"
    "\"typ\":\"%s\",\"sys\":%d,\"ciel\":%.3f,\"ilim\":%.2f,\"faza\":\"%s\",\"pct\":%d,"
    "\"tchl\":%d,\"tbat\":%s,\"whd\":%.2f,\"wh\":%.2f,\"pwm\":%d,\"ppwm\":%d,\"err\":%d,\"noc\":%d}",
    st.c_str(), voltageInput, currentInput, powerInput, voltageOutput, currentOutput,
    PROFILY[n.typ].nazov, systemVolty, cielPreFazu(automat, n, teplotaBaterie, teplotaBaterieOk, nasobok),
    n.iNab, nazovFazy(automat.faza), batteryPercent, teplotaChladic, tbat, WhDnes, Wh, PWM, PPWM, ERR, nocnyRezim ? 1 : 0);
  server.send(200, "application/json", buf);
}

static void moznost(String& h, int hodnota, int vybrana, const char* text) {
  h += "<option value='"; h += hodnota; h += "'";
  if (hodnota == vybrana) h += " selected";
  h += ">"; h += text; h += "</option>";
}
static void pole(String& h, const char* meno, const char* popis, float hodnota, int des, float krok) {
  h += "<tr><td>"; h += popis; h += "</td><td><input name='"; h += meno; h += "' type='number' step='";
  h += String(krok, des); h += "' value='"; h += String(hodnota, des); h += "'></td></tr>";
}

void handleNastaveniaForm() {
  Nastavenia n = kopiaNastaveni();
  float nas = (n.systemV != 0) ? n.systemV / 12.0f : nasobok;
  String h;
  h.reserve(5000);
  h += F("<!DOCTYPE html><html lang='sk'><head><meta charset='utf-8'><meta name='viewport' content='width=device-width,initial-scale=1'>"
         "<title>Nastavenia</title><style>body{font-family:sans-serif;margin:12px;max-width:520px}td{padding:4px}"
         "input,select{width:150px}.p{color:#555;font-size:90%}</style></head><body><h2>Nastavenia</h2>");
  if (server.hasArg("ok")) h += F("<p style='color:green'>Uložené.</p>");
  h += F("<form method='post' action='/nastavenia'><table>");
  h += F("<tr><td>Typ batérie</td><td><select name='typ'>");
  for (int i = 0; i < BAT_POCET; i++) moznost(h, i, n.typ, PROFILY[i].nazov);
  h += F("</select></td></tr><tr><td>Systém</td><td><select name='sys'>");
  moznost(h, 0, n.systemV, "automaticky"); moznost(h, 12, n.systemV, "12 V"); moznost(h, 24, n.systemV, "24 V");
  h += F("</select></td></tr><tr><td colspan='2'><label><input type='checkbox' name='odp' style='width:auto'> "
         "načítať odporúčané napätia pre typ</label></td></tr>");
  h += "<tr><td colspan='2' class='p'>Napätia pre systém "; h += String((int)(12 * nas)); h += " V:</td></tr>";
  pole(h, "vabs", "Absorpcia (V)", n.vAbs * nas, 2, 0.05f);
  pole(h, "vfl", "Float (V)", n.vFloat * nas, 2, 0.05f);
  h += F("<tr><td>Float</td><td><select name='flz'>");
  moznost(h, 1, n.floatZap, "zapnutý"); moznost(h, 0, n.floatZap, "vypnutý (po nabití stop)");
  h += F("</select></td></tr>");
  pole(h, "vreb", "Znova nabiť pod (V)", n.vRebulk * nas, 2, 0.05f);
  pole(h, "vmin", "0 % pri (V)", n.vMin * nas, 2, 0.05f);
  pole(h, "inab", "Max. nabíjací prúd (A)", n.iNab, 1, 0.5f);
  pole(h, "ikon", "Koncový prúd absorpcie (A)", n.iKoniec, 1, 0.1f);
  pole(h, "tabs", "Max. čas absorpcie (min)", n.absMaxMin, 0, 10);
  pole(h, "vent", "Ventilátor od (°C)", n.ventTepl, 0, 1);
  pole(h, "maxt", "Vypnutie pri (°C)", n.maxTepl, 0, 1);
  h += F("<tr><td>WiFi</td><td><select name='wifi'>");
  moznost(h, 2, n.wifiRezim, "len cez deň"); moznost(h, 1, n.wifiRezim, "stále"); moznost(h, 0, n.wifiRezim, "vypnutá");
  h += F("</select></td></tr><tr><td>Podsvietenie LCD</td><td><select name='lcd'>");
  moznost(h, 0, n.podsvietenie, "stále"); moznost(h, 1, n.podsvietenie, "30 s"); moznost(h, 2, n.podsvietenie, "5 min");
  h += F("</select></td></tr><tr><td>Sériová linka</td><td><select name='ser'>");
  moznost(h, 0, n.serialRezim, "vypnutá"); moznost(h, 1, n.serialRezim, "prehľad"); moznost(h, 2, n.serialRezim, "CSV");
  h += F("</select></td></tr><tr><td>Prevodník ADC</td><td><select name='adc'>");
  moznost(h, 0, n.adcTyp, "automaticky"); moznost(h, 1, n.adcTyp, "ADS1015"); moznost(h, 2, n.adcTyp, "ADS1115");
  h += F("</select></td></tr></table><p class='p'>Pri zmene typu batérie sa vždy načítajú odporúčané napätia. "
         "Hodnoty mimo bezpečného rozsahu sa obmedzia. Zmena ADC platí po reštarte.</p>"
         "<button type='submit'>Uložiť</button></form>"
         "<form method='post' action='/tovarenske' onsubmit=\"return confirm('Obnoviť továrenské nastavenia?')\">"
         "<button type='submit'>Továrenské nastavenia</button></form><p><a href='/'>Späť</a></p></body></html>");
  server.send(200, "text/html; charset=utf-8", h);
}

void handleNastaveniaPost() {
  Nastavenia n = kopiaNastaveni();
  float nas = (n.systemV != 0) ? n.systemV / 12.0f : nasobok;
  uint8_t povodnyTyp = n.typ;
  if (server.hasArg("typ")) n.typ = (uint8_t)server.arg("typ").toInt();
  if (server.hasArg("sys")) n.systemV = (uint8_t)server.arg("sys").toInt();
  bool odporucane = server.hasArg("odp") || n.typ != povodnyTyp;
  if (odporucane) {
    nacitajOdporucane(n, n.typ);
  } else {
    if (server.hasArg("vabs")) n.vAbs    = server.arg("vabs").toFloat() / nas;
    if (server.hasArg("vfl"))  n.vFloat  = server.arg("vfl").toFloat()  / nas;
    if (server.hasArg("vreb")) n.vRebulk = server.arg("vreb").toFloat() / nas;
    if (server.hasArg("vmin")) n.vMin    = server.arg("vmin").toFloat() / nas;
    if (server.hasArg("tabs")) n.absMaxMin = (uint16_t)server.arg("tabs").toInt();
    if (server.hasArg("flz"))  n.floatZap  = (uint8_t)server.arg("flz").toInt();
  }
  if (server.hasArg("inab")) n.iNab    = server.arg("inab").toFloat();
  if (server.hasArg("ikon")) n.iKoniec = server.arg("ikon").toFloat();
  if (server.hasArg("vent")) n.ventTepl = (uint8_t)server.arg("vent").toInt();
  if (server.hasArg("maxt")) n.maxTepl  = (uint8_t)server.arg("maxt").toInt();
  if (server.hasArg("wifi")) n.wifiRezim = (uint8_t)server.arg("wifi").toInt();
  if (server.hasArg("lcd"))  n.podsvietenie = (uint8_t)server.arg("lcd").toInt();
  if (server.hasArg("ser"))  n.serialRezim = (uint8_t)server.arg("ser").toInt();
  if (server.hasArg("adc"))  n.adcTyp = (uint8_t)server.arg("adc").toInt();
  skontrolujNastavenia(n);
  webPoslalNastavenia(n);
  server.sendHeader("Location", "/nastavenia?ok=1");
  server.send(303);
}

void handleTovarenske() {
  tovarenskeZWebu = true;
  server.sendHeader("Location", "/nastavenia?ok=1");
  server.send(303);
}

void WiFi_Setup() {
  server.on("/", handleRoot);
  server.on("/api/stav", handleStav);
  server.on("/nastavenia", HTTP_GET, handleNastaveniaForm);
  server.on("/nastavenia", HTTP_POST, handleNastaveniaPost);
  server.on("/tovarenske", HTTP_POST, handleTovarenske);
  server.onNotFound([]() { server.send(404, "text/plain", "Nenájdené"); });
  WiFi.mode(WIFI_OFF);
}

void WiFi_Loop() {
  bool chcem = (nast.wifiRezim == 1) || (nast.wifiRezim == 2 && !nocnyRezim);
  if (chcem && !wifiBezi) {
    WiFi.mode(WIFI_AP);
    WiFi.softAP(AP_SSID, AP_HESLO);
    server.begin();
    wifiBezi = true;
    Serial.printf("> WiFi zapnutá: %s, http://%s\n", AP_SSID, WiFi.softAPIP().toString().c_str());
  } else if (!chcem && wifiBezi) {
    server.stop();
    WiFi.softAPdisconnect(true);
    WiFi.mode(WIFI_OFF);
    wifiBezi = false;
    Serial.println("> WiFi vypnutá");
  }
  if (wifiBezi) {
    server.handleClient();
    vTaskDelay(pdMS_TO_TICKS(5));
  } else {
    vTaskDelay(pdMS_TO_TICKS(500));
  }
}
