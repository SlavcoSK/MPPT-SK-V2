/* ============================================================================
 *  MPPT_SK_V2 – solárny MPPT regulátor nabíjania na ESP32
 *  Hardvér: PROJECT FUGU (TechBuilder / Angelo Casimiro), Slavkova DPS
 *  Vychádza z: FUGU V1.10 (originál) + Slavkove verzie V1.12 a V1.2
 *  ---------------------------------------------------------------------------
 *  ČO VIE:
 *   - batérie: olovené mokré, AGM, GEL, LiFePO4; systém 12 V / 24 V (aj automaticky)
 *   - trojfázové nabíjanie BULK → ABSORPCIA → FLOAT (LiFePO4: float voliteľný)
 *   - koniec absorpcie podľa koncového prúdu alebo max. času
 *   - MPPT (Perturb & Observe s priemerovaním) + prúdový a napäťový limit
 *   - mrak počas dňa NERESETUJE fázu, nový cyklus až ráno po noci
 *   - teplotná kompenzácia len z teplomera na batérii (DS18B20, voliteľný)
 *   - LiFePO4: blokovanie nabíjania pod 0 °C / nad 45 °C (ak je teplomer na batérii)
 *   - ochrany: prepätie/podpätie, nadprúd, prehriatie, chyba ADC, chyba teplomera
 *   - nočný úsporný režim (menič vyp., WiFi vyp., CPU 80 MHz, podsvietenie vyp.)
 *   - LCD 16x2 menu po slovensky (bez diakritiky – LCD ju nevie)
 *   - WiFi prístupový bod + webová stránka (stav a nastavenia), funguje bez internetu
 *   - nastavenia v EEPROM s kontrolným súčtom, pri chybe továrenské (AGM 12 V, 5 A)
 *  ---------------------------------------------------------------------------
 *  KOMPILÁCIA: Arduino IDE / arduino-cli, doska „ESP32 Dev Module“,
 *   jadro esp32 2.x aj 3.x. Knižnice: Adafruit ADS1X15, LiquidCrystal I2C.
 *   Voliteľne (TEPLOMER_BATERIE_PIN >= 0): OneWire, DallasTemperature.
 *  SÉRIOVÝ MONITOR: 115200 Bd. Príkaz „?“ vypíše stav, „h“ pomoc.
 *  ---------------------------------------------------------------------------
 *  BEZPEČNOSŤ: prvé spustenie vždy s laboratórnym zdrojom namiesto panelu
 *  a s obmedzeným prúdom, až potom s batériou. Pozri NAVOD.md.
 * ========================================================================== */

#include "logika.h"
#include <EEPROM.h>
#include <Wire.h>
#include <WiFi.h>
#include <WebServer.h>
#include <LiquidCrystal_I2C.h>
#include <Adafruit_ADS1X15.h>

// ================================================================ VERZIA
const char* FW_VERZIA = "2.0";
const char* FW_DATUM  = "2026-12-29";

// ================================================================ PINY (Slavkova DPS = FUGU originál)
#define backflow_MOSFET 27
#define buck_IN         33
#define buck_EN         32
#define LED             2
#define FAN             16
#define ADC_ALERT       34   // FUGU: 34 (V1.2 to mala omylom prehodené s teplomerom)
#define TempSensor      35   // FUGU: 35 = NTC na chladiči
#define buttonLeft      18
#define buttonRight     17
#define buttonBack      19
#define buttonSelect    23

// Teplomer DS18B20 NA BATÉRII (voliteľný). -1 = nie je zapojený.
// Ak ho pripojíš, zadaj voľný GPIO (napr. 25 alebo 26 – over na DPS) a pull-up 4,7k na 3,3 V.
#define TEPLOMER_BATERIE_PIN -1

// Chyba NTC na chladiči (odpojený / skrat) zastaví nabíjanie. 0 = len upozorní.
#define TEPLOMER_CHLADICA_POVINNY 1

// ================================================================ WiFi prístupový bod
const char* AP_SSID  = "MPPT-Regulator";
const char* AP_HESLO = "mppt1234";          // ZMEŇ! (min. 8 znakov)

// ================================================================ KALIBRÁCIA (FUGU)
float
  inVoltageDivRatio  = 40.2156f,   // delič vstupného napätia
  outVoltageDivRatio = 24.5000f,   // delič výstupného napätia
  currentSensV       = 0.0660f,    // ACS712-30A: 66 mV/A
  currentMidPoint    = 2.5250f,    // stred snímača prúdu (dolaďuje sa automaticky)
  ntcResistance      = 10000.0f,   // NTC na chladiči (10k)
  efficiencyRate     = 1.0000f,    // účinnosť pre výpočet výstupného prúdu (1.0 = bezpečný odhad)
  PWM_MaxDC          = 97.0f,      // max. strieda (%)
  vInMax             = 80.0f,      // max. vstupné napätie HW (V)
  currentInAbsolute  = 31.0f,      // max. vstupný prúd HW (A)
  currentOutAbsolute = 50.0f,      // max. výstupný prúd HW (A)
  vBatNiet           = 9.0f,       // pod týmto napätím = batéria nepripojená
  vSystemMin         = 10.0f;      // FLV: vstup aj výstup pod týmto = napájanie len z USB
int
  pwmResolution = 11,              // 11 bit
  pwmFrequency  = 39000;           // 39 kHz (FUGU)

// ================================================================ OBJEKTY
LiquidCrystal_I2C lcd(0x27, 16, 2);   // Slavkova DPS: 16x2, adresa 0x27
Adafruit_ADS1015 ads1015;
Adafruit_ADS1115 ads1115;
Adafruit_ADS1X15* ads = &ads1015;
TaskHandle_t Core2;

// ================================================================ NASTAVENIA A STAV
Nastavenia nast;                    // aktuálne platné nastavenia (mení len jadro 1)
volatile bool zmenaZWebu = false;   // web (jadro 0) pripravil zmenu
Nastavenia    nastZWebu;            // zmena z webu, aplikuje jadro 1
volatile bool tovarenskeZWebu = false;

StavAutomat automat;
MpptStav    mppt;

// merania
float voltageInput = 0, voltageOutput = 0, currentInput = 0, currentOutput = 0;
float powerInput = 0, powerOutput = 0;
float vBatF = 0, iOutF = 0, iOutRychly = 0;   // filtrované hodnoty
int   teplotaChladic = 25;
float teplotaBaterie = 25; bool teplotaBaterieOk = false;
bool  adcOk = false; bool adcJe1115 = false;

// systém
float nasobok = 1.0f; bool systemUrceny = false; uint8_t systemVolty = 0;
int   pwmMax = 0, pwmMaxLimited = 0, PWM = 0, PPWM = 0;
bool  buckEnable = false, bypassEnable = false, fanStatus = false;
bool  slnko = false, nocnyRezim = false;
bool  REC = true;        // pri ďalšom štarte meniča nastaviť PWM na PPWM
int   batteryPercent = 0;

// chyby (1 = aktívna)
bool OTE = 0, IOC = 0, OOC = 0, OOV = 0, IOV = 0, FLV = 0, BNC = 0, ADE = 0, TSE = 0, TBL = 0, SYV = 0;
int  ERR = 0;

// energia
double Wh = 0, WhDnes = 0;
unsigned long casZapnutiaS = 0;

// časy
unsigned long prevRoutineMillis = 0, prevSerialMillis = 0, prevLCDMillis = 0;
unsigned long loopTimeUs = 0;

// ================================================================ JADRO 0: WiFi
void coreTwo(void* pvParameters) {
  WiFi_Setup();
  while (true) {
    WiFi_Loop();
  }
}

// ================================================================ JADRO 1: SETUP
void setup() {
  Serial.begin(115200);
  delay(50);
  Serial.println();
  Serial.printf("> MPPT_SK_V2 verzia %s (%s) – štart\n", FW_VERZIA, FW_DATUM);

  // GPIO – menič hneď vypnúť
  pinMode(buck_EN, OUTPUT);        digitalWrite(buck_EN, LOW);
  pinMode(backflow_MOSFET, OUTPUT); digitalWrite(backflow_MOSFET, LOW);
  pinMode(LED, OUTPUT); pinMode(FAN, OUTPUT);
  pinMode(TempSensor, INPUT); pinMode(ADC_ALERT, INPUT);
  pinMode(buttonLeft, INPUT); pinMode(buttonRight, INPUT);
  pinMode(buttonBack, INPUT); pinMode(buttonSelect, INPUT);

  // PWM
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcAttach(buck_IN, pwmFrequency, pwmResolution);
  ledcWrite(buck_IN, 0);
#else
  ledcSetup(0, pwmFrequency, pwmResolution);
  ledcAttachPin(buck_IN, 0);
  ledcWrite(0, 0);
#endif
  pwmMax = (1 << pwmResolution) - 1;
  pwmMaxLimited = (int)(PWM_MaxDC * pwmMax / 100.0f);
  buck_Disable();

  // nastavenia
  EEPROM.begin(512);
  nacitajNastavenia();

  // I2C, ADC, LCD
  Wire.begin();
  ADC_Init();
  LCD_Init();
  Teplomer_Init();

  startAutomatu(automat, nast);

  // WiFi na jadre 0
  xTaskCreatePinnedToCore(coreTwo, "coreTwo", 8192, NULL, 1, &Core2, 0);

  Serial.println("> Pripravené. Príkaz ? = stav, h = pomoc");
}

// ================================================================ JADRO 1: LOOP
void loop() {
  unsigned long t0 = micros();
  Read_Sensors();          // 2_Senzory
  Device_Protection();     // 3_Ochrany
  Charging_Algorithm();    // 4_Nabijanie
  System_Processes();      // 5_System
  Onboard_Telemetry();     // 6_Serial
  LCD_Menu();              // 8_LCD_Menu
  loopTimeUs = micros() - t0;
  if (nocnyRezim) delay(200);       // v noci pomaly – šetrí energiu
}
