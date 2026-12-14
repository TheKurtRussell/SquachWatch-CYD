// Ragnar face for the M5Stack Tab5 (ESP32-P4) — the "face" half of the
// C.H.I.P. + Tab5 Bjorn/Ragnar cyberdeck.
//
// It joins WiFi (station mode, through the Tab5's C6), polls the Ragnar recon
// agent on the C.H.I.P. (its /face endpoint — compact key=value text, no JSON
// parser needed), and draws Ragnar with his saga rank, XP, and the villages
// and loot he has found. It leans up with the numbers.
//
// SAFETY: this brings the panel up through M5GFX exactly the way SquatchWatch's
// own tab5 build does (M5GFX programs the PI4IO expanders that gate the panel
// AND the battery charger), so charging and the P4<->C6 link are left in the
// same state SquatchWatch leaves them. It never reflashes the C6. It is its own
// app in its own build env; your SquatchWatch flasher restores the Tab5 anytime.
//
// Built only when -DRAGNAR is set (the [env:tab5-ragnar] build). Under every
// other env this file compiles to nothing, so it can sit in src/ next to the
// SquatchWatch sources without colliding with their main.cpp.
#if defined(RAGNAR)

#include <Arduino.h>
#include <M5GFX.h>
#include <WiFi.h>
#include <HTTPClient.h>

// ---- config (injected at build time from GitHub Actions secrets/vars) -------
// CI writes src/ragnar_secrets.h from your repo secrets; it is git-ignored so
// nothing sensitive is committed. Falls back to the defaults below if absent.
#if defined(__has_include)
#  if __has_include("ragnar_secrets.h")
#    include "ragnar_secrets.h"
#  endif
#endif

#ifndef RAGNAR_WIFI_SSID
#define RAGNAR_WIFI_SSID ""
#endif
#ifndef RAGNAR_WIFI_PASS
#define RAGNAR_WIFI_PASS ""
#endif
#ifndef RAGNAR_URL
#define RAGNAR_URL "http://192.168.0.177:8000/face"
#endif
#ifndef RAGNAR_POLL_MS
#define RAGNAR_POLL_MS 15000
#endif
#ifndef SERIAL_BAUD
#define SERIAL_BAUD 115200
#endif

// ---- palette (RGB565) -------------------------------------------------------
static constexpr uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) {
    return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}
static const uint16_t COL_BG    = rgb(14, 11, 7);
static const uint16_t COL_PANEL = rgb(28, 22, 13);
static const uint16_t COL_EDGE  = rgb(70, 54, 28);
static const uint16_t COL_AMBER = rgb(200, 146, 46);
static const uint16_t COL_GOLD  = rgb(224, 184, 72);
static const uint16_t COL_PARCH = rgb(232, 217, 181);
static const uint16_t COL_DIM   = rgb(140, 120, 86);
static const uint16_t COL_CYAN  = rgb(96, 176, 184);
static const uint16_t COL_RED   = rgb(176, 64, 52);
static const uint16_t COL_STEEL = rgb(120, 132, 142);
static const uint16_t COL_STEELD= rgb(74, 82, 92);

static M5GFX   display;
static M5Canvas canvas(&display);   // full-screen off-screen buffer in PSRAM

static int SCR_W = 1280, SCR_H = 720;

// ---- the data Ragnar reads from the C.H.I.P. --------------------------------
struct Face {
    bool    ok = false;          // agent answered this poll
    bool    linked = false;      // we have ever had a good read
    String  rank = "Thrall";
    int     level = 1;
    long    xp = 0;
    long    xpToNext = 0;
    int     villages = 0;
    int     standing = 0;
    int     loot = 0;
    String  next = "";
    String  treasures = "";
    String  lastScan = "";
    bool    scanning = false;
};
static Face face;

static String valueFor(const String& body, const char* key) {
    String k = String(key) + "=";
    int at = 0;
    while (at < (int)body.length()) {
        int nl = body.indexOf('\n', at);
        if (nl < 0) nl = body.length();
        String line = body.substring(at, nl);
        if (line.startsWith(k)) return line.substring(k.length());
        at = nl + 1;
    }
    return String();
}

static bool parseFace(const String& body, Face& f) {
    if (valueFor(body, "ok") != "1") return false;
    f.ok       = true;
    f.linked   = true;
    f.rank     = valueFor(body, "rank");
    f.level    = valueFor(body, "level").toInt();
    f.xp       = valueFor(body, "xp").toInt();
    f.xpToNext = valueFor(body, "xp_to_next").toInt();
    f.villages = valueFor(body, "villages").toInt();
    f.standing = valueFor(body, "standing").toInt();
    f.loot     = valueFor(body, "loot").toInt();
    f.next     = valueFor(body, "next");
    f.treasures= valueFor(body, "treasures");
    f.lastScan = valueFor(body, "last_scan");
    f.scanning = valueFor(body, "scanning") == "1";
    if (f.rank.length() == 0) f.rank = "Thrall";
    return true;
}

// ---- drawing ---------------------------------------------------------------
static void label(int x, int y, const String& s, uint16_t c, int size) {
    canvas.setTextColor(c);
    canvas.setTextSize(size);
    canvas.setTextDatum(textdatum_t::top_left);
    canvas.drawString(s, x, y);
}
static void labelR(int x, int y, const String& s, uint16_t c, int size) {
    canvas.setTextColor(c);
    canvas.setTextSize(size);
    canvas.setTextDatum(textdatum_t::top_right);
    canvas.drawString(s, x, y);
}
static void labelC(int cx, int y, const String& s, uint16_t c, int size) {
    canvas.setTextColor(c);
    canvas.setTextSize(size);
    canvas.setTextDatum(textdatum_t::top_center);
    canvas.drawString(s, cx, y);
}

// A stylised Viking helm whose horns grow and metal brightens with the level.
static void drawRagnar(int cx, int cy, int level) {
    const int tier = level < 1 ? 1 : (level > 7 ? 7 : level);
    const uint16_t metal = (tier >= 5) ? COL_GOLD : COL_STEEL;
    const uint16_t metalD = (tier >= 5) ? COL_AMBER : COL_STEELD;
    const int R = 150;                     // helm dome radius

    // horns — length scales with tier
    const int hornLen = 40 + tier * 22;
    const int hornW = 46;
    // left horn
    canvas.fillTriangle(cx - R + 18, cy - R + 60, cx - R - hornW, cy - R - hornLen,
                        cx - R + 44, cy - R + 30, metal);
    canvas.fillTriangle(cx - R + 18, cy - R + 60, cx - R - hornW, cy - R - hornLen,
                        cx - R - hornW + 16, cy - R - hornLen + 8, metalD);
    // right horn (mirror)
    canvas.fillTriangle(cx + R - 18, cy - R + 60, cx + R + hornW, cy - R - hornLen,
                        cx + R - 44, cy - R + 30, metal);
    canvas.fillTriangle(cx + R - 18, cy - R + 60, cx + R + hornW, cy - R - hornLen,
                        cx + R + hornW - 16, cy - R - hornLen + 8, metalD);

    // dome
    canvas.fillCircle(cx, cy, R, metal);
    canvas.fillRect(cx - R, cy, R * 2, R, metal);          // skirt of the helm
    canvas.fillRect(cx - R, cy + R - 2, R * 2, 10, metalD);
    // rivet band
    canvas.fillRect(cx - R, cy - 6, R * 2, 16, metalD);
    for (int i = -R + 20; i <= R - 20; i += 40)
        canvas.fillCircle(cx + i, cy + 2, 5, COL_GOLD);
    // nose guard
    canvas.fillRect(cx - 14, cy - 6, 28, R + 40, metalD);
    canvas.fillRect(cx - 10, cy - 6, 20, R + 36, metal);
    // eye shadows
    canvas.fillRect(cx - 90, cy + 36, 60, 30, COL_BG);
    canvas.fillRect(cx + 30, cy + 36, 60, 30, COL_BG);
    // eyes glow when a scan is running
    const uint16_t eye = face.scanning ? COL_CYAN : COL_RED;
    canvas.fillCircle(cx - 60, cy + 51, 11, eye);
    canvas.fillCircle(cx + 60, cy + 51, 11, eye);
}

static void panel(int x, int y, int w, int h) {
    canvas.fillRoundRect(x, y, w, h, 14, COL_PANEL);
    canvas.drawRoundRect(x, y, w, h, 14, COL_EDGE);
}

static void statTile(int x, int y, int w, int h, const String& big,
                     const String& cap, uint16_t accent) {
    panel(x, y, w, h);
    canvas.fillRect(x, y, 8, h, accent);
    labelC(x + w / 2, y + 18, big, COL_PARCH, 7);
    labelC(x + w / 2, y + h - 34, cap, COL_DIM, 2);
}

static void drawXpBar(int x, int y, int w, int h) {
    // How far through the current tier: xpToNext is XP remaining to next rank.
    long span = face.xpToNext + 1;                 // avoid /0 at max rank
    float frac = 1.0f;
    if (face.next.length() && span > 0) {
        // crude but honest: fraction of this tier already earned is unknown
        // without thresholds, so show the climb toward the next rank instead.
        frac = 1.0f - (float)face.xpToNext / (float)(face.xpToNext + 60 + 1);
        if (frac < 0.03f) frac = 0.03f;
        if (frac > 1.0f) frac = 1.0f;
    }
    panel(x, y, w, h);
    int iw = (int)((w - 10) * frac);
    canvas.fillRoundRect(x + 5, y + 5, iw < 8 ? 8 : iw, h - 10, 8, COL_AMBER);
    String cap;
    if (face.next.length())
        cap = String(face.xp) + " XP  -  " + String(face.xpToNext) +
              " to " + face.next;
    else
        cap = String(face.xp) + " XP  -  max rank";
    labelC(x + w / 2, y + h / 2 - 8, cap, COL_BG, 2);
}

static void render() {
    canvas.fillScreen(COL_BG);

    // title bar
    labelC(120, 24, "RAGNAR", COL_AMBER, 5);
    canvas.drawFastHLine(30, 92, SCR_W - 60, COL_EDGE);
    // link status, top right
    const bool wifi = WiFi.status() == WL_CONNECTED;
    String st = !wifi ? "WIFI DOWN"
              : (face.ok ? (face.scanning ? "SCANNING" : "LINKED")
                         : (face.linked ? "STALE" : "NO AGENT"));
    uint16_t stc = (!wifi || !face.linked) ? COL_RED
                 : (face.scanning ? COL_CYAN : COL_AMBER);
    labelR(SCR_W - 34, 30, st, stc, 3);

    // left: the character
    panel(30, 110, 440, SCR_H - 150);
    drawRagnar(250, 300, face.level);
    labelC(250, 470, face.rank, COL_GOLD, 5);
    labelC(250, 530, "Saga rank " + String(face.level), COL_DIM, 2);

    // right column
    const int rx = 500, rw = SCR_W - rx - 30;
    drawXpBar(rx, 110, rw, 90);

    const int tw = (rw - 2 * 20) / 3;
    const int ty = 220, th = 190;
    statTile(rx,                 ty, tw, th, String(face.villages), "VILLAGES FOUND", COL_AMBER);
    statTile(rx + tw + 20,       ty, tw, th, String(face.standing), "STILL STANDING", COL_CYAN);
    statTile(rx + 2 * (tw + 20), ty, tw, th, String(face.loot),     "LOOT",           COL_GOLD);

    // treasures
    const int yy = 430;
    panel(rx, yy, rw, 150);
    label(rx + 16, yy + 12, "TREASURES", COL_DIM, 2);
    int chx = rx + 16, chy = yy + 50;
    if (face.treasures.length() == 0) {
        label(chx, chy, "- none yet -", COL_DIM, 3);
    } else {
        int at = 0;
        while (at < (int)face.treasures.length()) {
            int comma = face.treasures.indexOf(',', at);
            if (comma < 0) comma = face.treasures.length();
            String chip = face.treasures.substring(at, comma);  // name:count
            int cw = 12 + (int)chip.length() * 12 + 16;
            if (chx + cw > rx + rw - 16) { chx = rx + 16; chy += 56; }
            if (chy < yy + 150 - 40) {
                canvas.fillRoundRect(chx, chy, cw, 42, 8, COL_EDGE);
                label(chx + 10, chy + 11, chip, COL_PARCH, 2);
            }
            chx += cw + 10;
            at = comma + 1;
        }
    }

    // footer
    String foot = face.lastScan.length()
                ? ("Last sweep: " + face.lastScan)
                : "Awaiting first sweep...";
    label(rx, SCR_H - 46, foot, COL_DIM, 2);
    label(30, SCR_H - 46, String(RAGNAR_URL), COL_STEELD, 2);

    canvas.pushSprite(0, 0);
}

static void splash(const String& line1, const String& line2, uint16_t c) {
    canvas.fillScreen(COL_BG);
    labelC(SCR_W / 2, SCR_H / 2 - 80, "RAGNAR", COL_AMBER, 7);
    labelC(SCR_W / 2, SCR_H / 2 + 10, line1, c, 3);
    if (line2.length()) labelC(SCR_W / 2, SCR_H / 2 + 60, line2, COL_DIM, 2);
    canvas.pushSprite(0, 0);
}

// ---- wifi + fetch -----------------------------------------------------------
static void wifiConnect() {
    if (strlen(RAGNAR_WIFI_SSID) == 0) {
        splash("No WiFi configured", "set WIFI_SSID / WIFI_PASS in the build", COL_RED);
        return;
    }
    WiFi.mode(WIFI_STA);
    WiFi.begin(RAGNAR_WIFI_SSID, RAGNAR_WIFI_PASS);
    Serial.print("[ragnar] joining ");
    Serial.println(RAGNAR_WIFI_SSID);
    uint32_t t0 = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - t0 < 20000) {
        splash(String("Joining ") + RAGNAR_WIFI_SSID + " ...", "", COL_CYAN);
        delay(400);
    }
    if (WiFi.status() == WL_CONNECTED)
        Serial.println("[ragnar] wifi up: " + WiFi.localIP().toString());
    else
        Serial.println("[ragnar] wifi connect timed out");
}

static void poll() {
    if (WiFi.status() != WL_CONNECTED) { WiFi.reconnect(); return; }
    HTTPClient http;
    http.setConnectTimeout(4000);
    http.setTimeout(5000);
    if (!http.begin(RAGNAR_URL)) { face.ok = false; return; }
    int code = http.GET();
    if (code == 200) {
        String body = http.getString();
        Face nf = face;           // keep linked history
        if (parseFace(body, nf)) face = nf;
        else face.ok = false;
    } else {
        Serial.printf("[ragnar] GET %s -> %d\n", RAGNAR_URL, code);
        face.ok = false;          // keep last good numbers, just mark stale
    }
    http.end();
}

void setup() {
    Serial.begin(SERIAL_BAUD);
    delay(300);
    Serial.println("[ragnar] boot");
    display.init();               // brings up panel + power (PI4IO) the safe way
    display.setRotation(1);       // landscape 1280x720
    display.setBrightness(200);
    SCR_W = display.width();
    SCR_H = display.height();
    canvas.setPsram(true);
    canvas.setColorDepth(16);
    if (!canvas.createSprite(SCR_W, SCR_H)) {
        Serial.println("[ragnar] sprite alloc failed; drawing direct");
    }
    splash("Raising the warband...", "", COL_AMBER);
    wifiConnect();
    poll();
    render();
}

void loop() {
    static uint32_t last = 0;
    if (millis() - last >= RAGNAR_POLL_MS) {
        last = millis();
        poll();
        render();
    }
    delay(50);
}

#endif  // RAGNAR
