#include "wled.h"
#include "stab_logik.h"
/*
 * Usermod "Stab": Anzeige und Bedienung fuer den LED-Majorettenstab (eigene Platine ab Schaltplan 1.2)
 *   Einschalten        jede Haelfte zeigt den Akku in ihrem Kopf als Balken, danach schwaches Warteleuchten an beiden Enden
 *   kurz tippen        Balken (nicht waehrend einer Show)
 *   Sequenz (FPP)      danach bleibt der Stab dunkel, das Warteleuchten kommt erst nach einigen Minuten zurueck
 *   lange halten       Licht zieht sich zum Taster zurueck, dann schaltet der Anzeige-Chip die 5 V ab
 *   schwacher Akku     helle Bilder werden begrenzt, damit die Zellen nicht ueberlastet werden und die Show weiterlaeuft.
 *                      Der schwaechere Akku bestimmt, damit beide Haelften gleich hell bleiben
 *   kein WLAN          die beiden Enden blinken blau (bei schwachem Akku rot), statt ruhig zu leuchten
 * Auf anderen Boards erkennt der Usermod, dass die Platine fehlt, und gibt seine Pins wieder frei. Dann zeigt er nur das
 * Warteleuchten mit dem WLAN-Licht (Einstellung wlan-licht), ohne Akkustand und ohne Taster.
 * Der Anzeige-Chip meldet den Taster ueber kurze Low-Pulse (0.2 ms) auf EN_LINK: 1 = tippen, 2 = geht aus.
 * The chip in the button head also reports the voltage of its own cell with two longer pulses, see StabPulse.
 */
#ifndef STAB_AKKU_PIN
  #define STAB_AKKU_PIN 1
#endif
#ifndef STAB_TASTER_PIN
  #define STAB_TASTER_PIN 2
#endif

static StabPulse stabPulse;
static volatile int8_t stabPin = -1;
static void IRAM_ATTR stabFlanke() { stabPulse.flanke(digitalRead(stabPin), micros()); }

class UsermodStab : public Usermod {
  private:
    StabLogik logik;
    int8_t akkuPin = STAB_AKKU_PIN, tasterPin = STAB_TASTER_PIN;               // eingestellt, -1 = nicht vorhanden
    int8_t aPin = -1, tPin = -1;                                               // wirklich benutzt
    int16_t korrekturMv = 0;
    uint16_t dimmenAb = 3400;                                                  // mV unter Last, 0 = nie
    bool enabled = true, gestartet = false, bereit = false, leitungHoch = false, eigeneAenderung = false, gedimmt = false;
    bool ohnePlatine = false;                                                  // anderes Board: nur Warteleuchten und WLAN-Licht
    StabLogik::Bild altesBild = StabLogik::AUS;
    float mv = 0;                                                              // gemittelte Akkuspannung (Kopf A)
    float mvB = 0, zielB = 0;                                                  // cell B: smoothed and last reported, 0 = unknown
    uint8_t leitungAnders = 0;
    uint32_t gemeldetB = 0, letzteMessung = 0, letztesBild = 0, leitungSeit = 0, showEnde = 0, startZeit = 0;
    static const char _name[];

    // Akkuspannung in mV, Teiler 470k / 470k.  0 = keine Messung: WLED liefert 0, wenn der ADC gerade besetzt ist
    float akkuLesen(uint8_t anzahl) {
      uint32_t summe = 0; uint8_t gut = 0;
      for (uint8_t i = 0; i < anzahl; i++) { const int w = analogReadMilliVolts(aPin); if (w > 0) { summe += w; gut++; } }
      return gut ? 2.0f * summe / gut : 0.0f;
    }
    void messen(bool sofort) {
      if (aPin < 0) return;
      float v = akkuLesen(sofort ? 16 : 4);
      if (v == 0) return;
      v += korrekturMv;
      mv = (sofort || mv == 0) ? v : mv + (v - mv) / 8;
      // Unter Last bricht die Spannung ein. Der Prozentwert folgt darum nur, wenn gerade keine Show laeuft.
      if (sofort || (!logik.show && millis() - showEnde > 3000)) logik.setzeProzent(stabProzent(mv));
    }
    // Voltage of cell B as reported by the indicator chip in the button head
    void messenB(uint32_t jetzt) {
      if (const uint16_t neu = stabPulse.stand()) {
        zielB = neu; gemeldetB = jetzt;
        if (mvB == 0) mvB = neu;
        if (!logik.bekanntB || (!logik.show && jetzt - showEnde > 3000)) {
          const bool ersteMeldung = !logik.bekanntB;
          logik.setzeProzentB(stabProzent(neu), jetzt);
          if (ersteMeldung) strip.trigger();
        }
      }
      if (mvB != 0 && jetzt - gemeldetB > 20000) vergessenB();                 // chip or wire failed: keep going with cell A alone
    }
    void vergessenB() { mvB = zielB = 0; logik.vergissB(); }
    float mvSchwach() const { return mvB != 0 && mvB < mv ? mvB : mv; }
    void anschalten() {                                                        // Stab geht ein
      messen(true); logik.setzeWlan(WLED_CONNECTED, millis(), true); logik.start(); startZeit = millis();
      if (!bri) { eigeneAenderung = true; toggleOnOff(); stateUpdated(CALL_MODE_NO_NOTIFY); eigeneAenderung = false; }   // sonst bliebe alles dunkel
    }
    void showPruefen(uint32_t jetzt) {
      const bool show = realtimeMode != REALTIME_MODE_INACTIVE;
      if (logik.show && !show) showEnde = jetzt;
      logik.showLaeuft(show, jetzt);
    }
    // Strom des fertigen Bildes schaetzen (wie die Begrenzung von WLED) und bei schwachem Akku tiefer begrenzen.
    // Aendert nur die Helligkeit der Ausgaenge fuer dieses Bild, keine Einstellung von WLED.
    void stromBegrenzen() {
      const float anteil = aPin < 0 ? 1.0f : stabStromAnteil(mvSchwach(), dimmenAb);
      const uint8_t hell = min(255U, (unsigned)strip.getBrightness() * briMultiplier / 100U);   // wie scaledBri(), das es nicht in jeder WLED-Version gibt
      float k = 1.0f;
      if (anteil < 1.0f) {
        const float grenze = anteil * (BusManager::ablMilliampsMax() ? BusManager::ablMilliampsMax() : 3200);
        const bool gamma = gammaCorrectCol && !(realtimeMode && arlsDisableGammaCorrection && !realtimeOverride);
        float ma = 0;
        for (unsigned b = 0; b < BusManager::getNumBusses(); b++) {
          const Bus *bus = BusManager::getBus(b);
          if (!bus || !bus->isDigital()) continue;
          uint32_t summe = 0;
          for (unsigned i = bus->getStart(); i < bus->getStart() + bus->getLength(); i++) {
            uint32_t c = strip.getPixelColor(i); if (gamma) c = gamma32(c);
            summe += R(c) + G(c) + B(c);
          }
          ma += summe * (float)bus->getLEDCurrent() / 765.0f;
        }
        ma *= hell / 255.0f;
        if (ma > grenze) k = grenze / ma;
      }
      if (k < 1.0f || gedimmt) BusManager::setBrightness(k < 1.0f ? max(1, (int)(hell * k)) : hell);
      gedimmt = k < 1.0f;
    }
    void pinsFrei() {
      if (tPin >= 0) { if (bereit) detachInterrupt(digitalPinToInterrupt(tPin)); PinManager::deallocatePin(tPin, PinOwner::UM_Unspecified); }
      if (aPin >= 0) PinManager::deallocatePin(aPin, PinOwner::UM_Unspecified);
      if (gedimmt) { BusManager::setBrightness(min(255U, (unsigned)strip.getBrightness() * briMultiplier / 100U)); gedimmt = false; }
      aPin = -1; tPin = -1; stabPin = -1; bereit = false; ohnePlatine = false;
    }
    // Laeuft WLED auf der Stab-Platine?  Dort liegt am Taster-Pin immer ein festes Signal (U12 ueber 1 kOhm) und am Akku-Pin die
    // halbe Akkuspannung. Folgt der Taster-Pin den internen Pull-Widerstaenden, haengt nichts daran: anderes Board.
    bool platineErkannt() {
      if (tPin >= 0) {
        bool fest = false;
        for (uint8_t i = 0; i < 3 && !fest; i++) {
          pinMode(tPin, INPUT_PULLUP);   delayMicroseconds(200); const bool hoch = digitalRead(tPin);
          pinMode(tPin, INPUT_PULLDOWN); delayMicroseconds(200); const bool tief = !digitalRead(tPin);
          fest = !(hoch && tief);
        }
        pinMode(tPin, INPUT);
        if (!fest) return false;
      }
      if (aPin >= 0) {
        const float v = akkuLesen(16);
        if (v < 2400.0f || v > 4600.0f) return false;
      }
      return true;
    }
    bool platineStarten() {
      // Nur weitermachen, wenn alle eingestellten Pins frei sind, sonst gehoert das Board jemand anderem
      if (akkuPin >= 0 && digitalPinToAnalogChannel(akkuPin) >= 0 && PinManager::allocatePin(akkuPin, false, PinOwner::UM_Unspecified)) aPin = akkuPin;
      if (tasterPin >= 0 && PinManager::allocatePin(tasterPin, false, PinOwner::UM_Unspecified)) tPin = tasterPin;
      if (aPin != akkuPin || tPin != tasterPin) return false;
      if (aPin >= 0) pinMode(aPin, INPUT);
      if (!platineErkannt()) return false;
      if (tPin >= 0) { stabPin = tPin; attachInterrupt(digitalPinToInterrupt(tPin), stabFlanke, CHANGE); }
      return true;
    }
    static bool nurDigitaleLeds() {                                            // LED-Streifen, keine Matrix-Panels oder PWM-Lampen
      const unsigned n = BusManager::getNumBusses();
      for (unsigned b = 0; b < n; b++) { const Bus *bus = BusManager::getBus(b); if (!bus || !bus->isDigital()) return false; }
      return n > 0;
    }

  public:
    void setup() override {
      gestartet = true;
      if (!enabled || bereit) return;
      if (!platineStarten()) {
        pinsFrei();
        if (!logik.wlanLicht || !nurDigitaleLeds()) return;
        ohnePlatine = true;
      }
      logik.akku = aPin >= 0;
      stabPulse.leeren(); vergessenB(); leitungAnders = 0; bereit = true;
      leitungHoch = tPin < 0 || digitalRead(tPin);
      messen(true);
      logik.setzeWlan(WLED_CONNECTED, millis(), true);
      if (leitungHoch) logik.start(); else logik.aus();
      startZeit = millis();
    }

    void loop() override {
      if (!enabled || !bereit) return;
      const uint32_t jetzt = millis();

      // 1. Ist der Stab eingeschaltet? (am USB lebt der ESP auch bei ausgeschaltetem Stab)
      const bool hoch = tPin < 0 || digitalRead(tPin);
      // Several readings in a row: a single one could hit a pulse just when the loop was held up for more than 60 ms
      if (hoch == leitungHoch) { leitungSeit = jetzt; leitungAnders = 0; }
      else if (++leitungAnders > 3 && jetzt - leitungSeit > 60) {
        leitungHoch = hoch; leitungSeit = jetzt; leitungAnders = 0; stabPulse.leeren(); vergessenB();
        if (hoch) anschalten(); else { logik.aus(); strip.trigger(); }
      }
      if (leitungAnders > 200) leitungAnders = 200;
      if (leitungHoch && !bri && logik.grund != StabLogik::HAND && jetzt - startZeit < 1000) anschalten();

      // 2. Pulse vom Taster, erst auswerten, wenn keiner mehr kommt
      if (const uint8_t n = stabPulse.fertig(micros())) {
        if (leitungHoch) { if (n == 1) messen(false); logik.pulse(n); strip.trigger(); }
      }

      // 3. Show: jede Echtzeit-Quelle, also FSEQ ueber FPP, E1.31, DDP usw.
      showPruefen(jetzt);
      if (leitungHoch) messenB(jetzt);

      if (jetzt - letzteMessung > 250) {
        letzteMessung = jetzt; messen(false);
        mvB += (zielB - mvB) / 8;                                              // same speed as cell A, so the brightness never jumps
        if (logik.setzeWlan(WLED_CONNECTED, jetzt)) strip.trigger();
      }
      logik.takt(jetzt);
      if (logik.bild != altesBild) { altesBild = logik.bild; strip.trigger(); }
      if (logik.bewegt() && jetzt - letztesBild > 30) { letztesBild = jetzt; strip.trigger(); }
    }

    void handleOverlayDraw() override {
      if (!enabled || !bereit) return;
      if (logik.bild != StabLogik::AUS) malen();
      stromBegrenzen();
    }

    void malen() {
      const uint32_t jetzt = millis();
      // Am Ende einer Sequenz zeichnet WLED sofort sein Grundbild, noch vor dem naechsten loop().
      // Darum hier nochmals pruefen, sonst blitzt der Stab auf der dunklen Buehne kurz auf.
      showPruefen(jetzt);
      logik.beginneBild(jetzt);
      const uint16_t n = strip.getLengthTotal();
      const float skala = 255.0f / max((int)strip.getBrightness(), 1);         // Helligkeit unabhaengig vom WLED-Regler
      const bool gamma = gammaCorrectCol && !(realtimeMode && arlsDisableGammaCorrection && !realtimeOverride);
      auto wert = [skala](float v) -> uint8_t { v *= skala; return v >= 255.0f ? 255 : (uint8_t)(v + 0.5f); };
      for (uint16_t i = 0; i < n; i++) {
        StabFarbe f;
        if (!logik.pixel(i, n, jetzt, f)) continue;
        uint32_t c = RGBW32(wert(f.r), wert(f.g), wert(f.b), 0);
        if (c && gamma) c = gamma32inv(c);
        strip.setPixelColor(i, c);
      }
    }

    // Jemand bedient WLED selbst (App, Webseite): dann gilt sein Bild
    void onStateChange(uint8_t mode) override {
      if (eigeneAenderung || !bereit || mode == CALL_MODE_INIT || millis() - startZeit < 5000) return;
      logik.handbetrieb(bri > 0, millis());
    }

    void addToJsonInfo(JsonObject &root) override {
      if (!enabled) return;
      JsonObject user = root["u"]; if (user.isNull()) user = root.createNestedObject("u");
      if (!bereit || ohnePlatine || aPin < 0) {
        JsonArray a = user.createNestedArray(F("Stab-Akku"));
        a.add(!bereit ? F("keine Stab-Platine erkannt") : ohnePlatine ? F("keine Stab-Platine, nur WLAN-Licht") : F("nicht gemessen"));
        return;
      }
      char s[36];
      snprintf_P(s, sizeof(s), PSTR("%u %% (%.2f V)%s"), logik.prozent[StabLogik::KOPF_A], mv / 1000.0f, gedimmt ? ", gedimmt" : "");
      user.createNestedArray(F("Akku USB-Kopf")).add(s);
      JsonArray b = user.createNestedArray(F("Akku Taster-Kopf"));
      if (mvB == 0) { b.add(leitungHoch ? F("keine Meldung") : F("Stab ist aus")); return; }
      snprintf_P(s, sizeof(s), PSTR("%u %% (%.2f V)"), logik.prozent[StabLogik::KOPF_B], mvB / 1000.0f); b.add(s);
    }

    void addToConfig(JsonObject &root) override {
      JsonObject o = root.createNestedObject(FPSTR(_name));
      o[F("enabled")] = enabled;              o[F("akku-pin")] = akkuPin;            o[F("taster-pin")] = tasterPin;
      o[F("korrektur-mv")] = korrekturMv;     o[F("orange-unter")] = logik.orangeUnter; o[F("rot-unter")] = logik.rotUnter;
      o[F("balken-dauer")] = logik.balkenSekunden; o[F("balken-helligkeit")] = logik.balkenHell;
      o[F("warteleuchten")] = logik.warteleuchten; o[F("warte-helligkeit")] = logik.warteHell;
      o[F("warten-zurueck-nach")] = logik.zurueckMinuten; o[F("taster-am-ende")] = logik.tasterAmEnde;
      o[F("dimmen-ab-mv")] = dimmenAb;        o[F("wlan-licht")] = logik.wlanLicht;
    }
    void appendConfigData() override {
      oappend(F("addInfo('Stab:korrektur-mv',1,'mV');addInfo('Stab:orange-unter',1,'%');addInfo('Stab:rot-unter',1,'%');"));
      oappend(F("addInfo('Stab:balken-dauer',1,'s');addInfo('Stab:balken-helligkeit',1,'%');addInfo('Stab:warte-helligkeit',1,'%');"));
      oappend(F("addInfo('Stab:warten-zurueck-nach',1,'min nach der letzten Sequenz, 0 = nie');"));
      oappend(F("addInfo('Stab:dimmen-ab-mv',1,'mV, begrenzt helle Bilder bei schwachem Akku, 0 = nie');"));
      oappend(F("addInfo('Stab:wlan-licht',1,'Enden blinken, solange das WLAN fehlt');"));
    }
    bool readFromConfig(JsonObject &root) override {
      JsonObject o = root[FPSTR(_name)]; bool ok = !o.isNull();
      int8_t a = akkuPin, t = tasterPin;
      ok &= getJsonValue(o[F("enabled")], enabled, true);
      ok &= getJsonValue(o[F("akku-pin")], a, STAB_AKKU_PIN);
      ok &= getJsonValue(o[F("taster-pin")], t, STAB_TASTER_PIN);
      ok &= getJsonValue(o[F("korrektur-mv")], korrekturMv, 0);
      ok &= getJsonValue(o[F("orange-unter")], logik.orangeUnter, 60);
      ok &= getJsonValue(o[F("rot-unter")], logik.rotUnter, 25);
      ok &= getJsonValue(o[F("balken-dauer")], logik.balkenSekunden, 3);
      ok &= getJsonValue(o[F("balken-helligkeit")], logik.balkenHell, 15);
      ok &= getJsonValue(o[F("warteleuchten")], logik.warteleuchten, true);
      ok &= getJsonValue(o[F("warte-helligkeit")], logik.warteHell, 3);
      ok &= getJsonValue(o[F("warten-zurueck-nach")], logik.zurueckMinuten, 10);
      ok &= getJsonValue(o[F("taster-am-ende")], logik.tasterAmEnde, true);
      ok &= getJsonValue(o[F("dimmen-ab-mv")], dimmenAb, 3400);
      if (dimmenAb) dimmenAb = constrain(dimmenAb, 3000, 3700);
      logik.balkenHell = min((int)logik.balkenHell, 30);                       // mehr braucht nur unnoetig Strom
      logik.warteHell = min((int)logik.warteHell, 10);
      const bool alt = logik.wlanLicht;
      ok &= getJsonValue(o[F("wlan-licht")], logik.wlanLicht, true);
      const bool neu = a != akkuPin || t != tasterPin || !enabled || !bereit || (ohnePlatine && alt != logik.wlanLicht);
      akkuPin = a; tasterPin = t;
      if (gestartet && neu) { pinsFrei(); setup(); strip.trigger(); }          // Einstellungen im Betrieb geaendert
      return ok;
    }
    uint16_t getId() override { return USERMOD_ID_UNSPECIFIED; }
};
const char UsermodStab::_name[] PROGMEM = "Stab";

static UsermodStab stab;
REGISTER_USERMOD(stab);
