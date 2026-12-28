// Anzeige-Logik fuer den LED-Majorettenstab, ohne WLED-Abhaengigkeiten, damit sie am PC getestet werden kann.
#pragma once
#include <stdint.h>
#include <math.h>

struct StabFarbe { float r, g, b; };                 // gewuenschte LED-Helligkeit, 0..255 linear

class StabLogik {
  public:
    // ---- Einstellungen ----
    uint8_t  orangeUnter = 60, rotUnter = 25;        // Prozent
    uint8_t  balkenSekunden = 3, balkenHell = 15;    // s, Prozent
    bool     warteleuchten = true;
    uint8_t  warteHell = 3;                          // Prozent
    uint16_t zurueckMinuten = 10;                    // 0 = nie
    bool     tasterAmEnde = true;                    // Taster-Kopf ist das Ende der LED-Kette
    bool     wlanLicht = true;                       // ohne WLAN blinken die Enden, statt ruhig zu leuchten

    // ---- Zustand ----
    enum Bild : uint8_t { AUS, BALKEN, RUHE, AUSGEHEN, MELDEN };   // MELDEN = Enden kurz zeigen, auch auf der dunklen Buehne
    enum Grund : uint8_t { WARTEN, DUNKEL, HAND };   // was in Ruhe gilt.  HAND = jemand bedient WLED selbst
    Bild  bild = AUS;
    Grund grund = WARTEN;
    bool  show = false;
    bool  akku = true;                               // false = keine Akkumessung, also nie einen Balken zeigen
    uint8_t prozent = 50;

    void start() { grund = WARTEN; show = false; dunkelSeit = 0; setze(akku ? BALKEN : RUHE); }   // Stab eingeschaltet
    void aus()   { bild = AUS; show = false; }                                              // 5 V sind weg (ESP lebt nur am USB)
    void pulse(uint8_t n) {                                                                 // Meldung vom Taster
      if (bild == AUS || bild == AUSGEHEN) return;
      if (n >= 2) setze(AUSGEHEN);
      else if (n == 1 && !show) setze(akku ? BALKEN : MELDEN);                                           // die Show wird nie gestoert
    }
    void showLaeuft(bool ja, uint32_t jetzt) {
      if (bild == AUS) { show = ja; return; }
      if (ja && !show) { grund = DUNKEL; if (bild != AUSGEHEN) bild = RUHE; }
      if (!ja && show) dunkelSeit = jetzt;
      show = ja;
    }
    void handbetrieb(bool ja, uint32_t jetzt) {
      if (show) return;
      if (ja) grund = HAND; else if (grund == HAND) { grund = DUNKEL; dunkelSeit = jetzt; }
    }
    // Aussetzer unter 5 s zaehlen nicht, sonst flackert es.  true = Anzeige hat sich geaendert
    bool setzeWlan(bool ja, uint32_t jetzt, bool sofort = false) {
      const bool alt = wlan;
      if (ja) { wlan = true; wegGemerkt = false; }
      else if (sofort) wlan = false;
      else if (wlan) {
        if (!wegGemerkt) { wegGemerkt = true; wegSeit = jetzt; }
        else if (jetzt - wegSeit > 5000) { wlan = false; wegGemerkt = false; }
      }
      return wlan != alt;
    }
    void setzeProzent(uint8_t p) { prozent = p; if (p < rotUnter) rot = true; else if (p >= rotUnter + 3) rot = false; }

    void takt(uint32_t jetzt) {
      if (neu) return;                                                                      // Bild wurde noch nie gezeichnet
      // Nach dem Ausschalt-Licht fallen nach 1 s die 5 V weg. Laeuft der ESP dann immer noch, war die Meldung falsch:
      // zurueck zum vorherigen Bild, damit der Stab nicht mitten in der Show dunkel bleibt.
      if (bild == AUSGEHEN && jetzt - t0 > 2000) bild = RUHE;
      if (bild == MELDEN && jetzt - t0 > 3000) bild = RUHE;
      if (bild == BALKEN && jetzt - t0 > balkenSekunden * 1000UL + 600) {
        if (grund == DUNKEL && sucht()) setze(MELDEN); else bild = RUHE;                    // im Dunkeln blinkt es nur auf Nachfrage
      }
      if (grund == DUNKEL && !show && zurueckMinuten && jetzt - dunkelSeit > zurueckMinuten * 60000UL) grund = WARTEN;
    }
    // Muss fuer eine Animation laufend neu gezeichnet werden?
    bool bewegt() const { return bild == BALKEN || bild == AUSGEHEN || bild == MELDEN || (bild == RUHE && grund == WARTEN && (warteleuchten || sucht()) && !show); }

    void beginneBild(uint32_t jetzt) { if (neu) { t0 = jetzt; neu = false; } }              // Zeit zaehlt erst ab dem ersten Bild
    // true = Pixel uebermalen, false = WLED bestimmt
    bool pixel(uint16_t i, uint16_t n, uint32_t jetzt, StabFarbe &f) const {
      const uint32_t t = jetzt - t0;
      const uint16_t d = tasterAmEnde ? n - 1 - i : i;                                      // Abstand vom Taster
      f = {0, 0, 0};
      if (bild == AUSGEHEN) {
        if (t < 800 && d < n * (1.0f - t / 800.0f)) f = mal(255, 190, 120, balkenHell * 0.7f);
        return true;
      }
      if (show || bild == AUS) return false;
      if (bild == BALKEN) {
        uint16_t voll = (prozent * n + 50) / 100; if (voll < 1) voll = 1; if (voll > n) voll = n;
        if (t < 1000 && d >= n * t / 1000) return grund != HAND;                            // hier ist der Balken noch nicht
        if (d >= voll) { f = mal(255, 255, 255, balkenHell * 0.05f); return true; }
        if (prozent >= orangeUnter)   f = mal(0, 255, 25, balkenHell);
        else if (prozent >= rotUnter) f = mal(255, 85, 0, balkenHell);
        else                          f = mal(255, 0, 0, balkenHell);
        return true;
      }
      if (grund == HAND && bild != MELDEN) return false;
      if (bild == MELDEN || (grund == WARTEN && (warteleuchten || sucht()))) {
        const uint16_t e = d < n - 1 - d ? d : n - 1 - d;                                   // Abstand vom naeheren Ende
        if (e < 3) {
          float h = warteHell * (1.0f - 0.25f * e);
          if (sucht()) h = (t / 600) % 2 ? 0 : 2 * h;                                       // blinkt = kein WLAN, ruhig = verbunden
          f = rot ? mal(255, 0, 0, h) : sucht() ? mal(0, 70, 255, h) : mal(200, 215, 255, h);
        }
      }
      return true;                                                                          // sonst schwarz
    }

  private:
    uint32_t t0 = 0, dunkelSeit = 0, wegSeit = 0;
    bool neu = true, rot = false, wlan = false, wegGemerkt = false;
    bool sucht() const { return wlanLicht && !wlan; }
    void setze(Bild b) { bild = b; neu = true; }
    static StabFarbe mal(float r, float g, float b, float proz) { const float k = proz / 100.0f; return {r * k, g * k, b * k}; }
};

// Akkuspannung (mV, bei kleiner Last) -> Prozent, Richtwerte fuer eine Li-Ion-Zelle
inline uint8_t stabProzent(uint16_t mv) {
  static const uint16_t U[] = {3100, 3300, 3450, 3560, 3630, 3680, 3730, 3800, 3870, 3950, 4050, 4150};
  static const uint8_t  P[] = {   0,    3,   10,   20,   30,   40,   50,   60,   70,   80,   90,  100};
  if (mv <= U[0]) return 0;
  for (uint8_t i = 1; i < sizeof(P); i++) if (mv < U[i]) return P[i-1] + (uint32_t)(mv - U[i-1]) * (P[i] - P[i-1]) / (U[i] - U[i-1]);
  return 100;
}

// Kurze Low-Pulse auf EN_LINK zaehlen. Nur Pulse mit passender Laenge gelten (Soll 0.2 ms), Stoerungen und das Ausschalten nicht.
class StabPulse {
  public:
    inline __attribute__((always_inline)) void flanke(bool hoch, uint32_t us) {             // aus dem Interrupt
      if (!hoch) { gefallen = us; tief = true; return; }
      const uint32_t d = us - gefallen;
      if (tief && d >= 80 && d <= 1500) { zahl = zahl + 1; zuletzt = us; }
      tief = false;
    }
    uint8_t fertig(uint32_t us) {                                                           // Zahl der Pulse, sobald keiner mehr kommt
      if (!zahl || tief || us - zuletzt < 12000) return 0;
      const uint8_t n = zahl; zahl = 0; return n;
    }
    void leeren() { zahl = 0; tief = false; }
  private:
    volatile uint8_t zahl = 0;
    volatile bool tief = false;
    volatile uint32_t gefallen = 0, zuletzt = 0;
};

// Schwacher Akku: welcher Anteil des eingestellten LED-Stroms ist noch erlaubt?  mv = Spannung unter Last, ab = Beginn des Dimmens
//   ab 3400 mV: 3.4 V voll, 3.2 V 75 %, 3.0 V 50 %, 2.9 V und tiefer 30 %.  0 = nie dimmen.  Unter 2.5 V ist die Messung unglaubwuerdig.
inline float stabStromAnteil(float mv, uint16_t ab) {
  if (!ab || mv >= ab || mv < 2500.0f) return 1.0f;
  const float d = ab - mv;
  if (d <= 400.0f) return 1.0f - d / 800.0f;
  const float a = 0.5f - (d - 400.0f) / 500.0f;
  return a < 0.3f ? 0.3f : a;
}
