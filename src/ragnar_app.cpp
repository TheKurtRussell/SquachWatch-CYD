// Ragnar console for the M5Stack Tab5 (ESP32-P4) — the "face" + control head
// of the C.H.I.P. + Tab5 Bjorn/Ragnar cyberdeck.
//
// Screens: HOME (saga face), HOSTS (devices + drill-in detail with identify /
// ping / open-on-phone), AIRSPACE (passive WiFi survey). Buttons drive the
// C.H.I.P. agent's command channel. A HELP ("?") mode explains every term.
//
// Scope: authorized recon only — discovery, inventory, passive survey, ping,
// and opening a device's own web page. No attacks.
//
// SAFETY: panel/power/C6 come up through M5GFX exactly as the SquatchWatch
// Tab5 build does, so charging and the P4<->C6 link are untouched. Its own
// app in its own build; the SquatchWatch flasher restores the Tab5 anytime.
//
// Built only under -DRAGNAR (the [env:tab5-ragnar] build).
#if defined(RAGNAR)

#include <Arduino.h>
#include <M5GFX.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <esp_ota_ops.h>      // swap to the other app slot (SquatchWatch)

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

static M5GFX    display;
static M5Canvas canvas(&display);
static int SCR_W = 1280, SCR_H = 720;
static String gBase = "";

enum { SCR_HOME = 0, SCR_HOSTS, SCR_DETAIL, SCR_AIR };
static int  screen = SCR_HOME;
static bool helpMode = false;
static int  hostPage = 0, apPage = 0, selHost = 0;
static uint32_t refetchHostsAt = 0, refetchApsAt = 0;
static String toast = "";
static uint32_t toastUntil = 0;
static String openUrl = "";     // when set, the OPEN (QR) modal is showing

// ---- help -------------------------------------------------------------------
enum {
    H_NONE = 0, H_RANK, H_XP, H_VILLAGES, H_STANDING, H_LOOT, H_TREASURE,
    H_SCAN, H_RESCAN, H_DEEP, H_SURVEY, H_HOST, H_PORT, H_SSH, H_HTTP, H_HTTPS,
    H_SMB, H_RDP, H_DNS, H_FTP, H_TELNET, H_VNC, H_DB, H_PRINTER, H_MQTT,
    H_AP, H_SSID, H_BSSID, H_SIGNAL, H_ENC, H_HELPMODE,
    H_KIND, H_OS, H_TITLE, H_PING, H_OPEN, H_SWAP
};
static int helpOpen = H_NONE;

static const char* helpTitle(int t) {
    switch (t) {
        case H_RANK: return "Saga rank";
        case H_XP: return "XP";
        case H_VILLAGES: return "Villages found";
        case H_STANDING: return "Still standing";
        case H_LOOT: return "Loot";
        case H_TREASURE: return "Treasures";
        case H_SCAN: return "Scan now";
        case H_RESCAN: return "Rescan";
        case H_DEEP: return "Deep scan";
        case H_SURVEY: return "Survey airspace";
        case H_HOST: return "Host (device)";
        case H_PORT: return "Port / service";
        case H_SSH: return "SSH (port 22)";
        case H_HTTP: return "HTTP (port 80)";
        case H_HTTPS: return "HTTPS (port 443)";
        case H_SMB: return "SMB (ports 139/445)";
        case H_RDP: return "RDP (port 3389)";
        case H_DNS: return "DNS (port 53)";
        case H_FTP: return "FTP (port 21)";
        case H_TELNET: return "Telnet (port 23)";
        case H_VNC: return "VNC (port 5900)";
        case H_DB: return "Database port";
        case H_PRINTER: return "Printer (port 9100)";
        case H_MQTT: return "MQTT (port 1883)";
        case H_AP: return "Access point";
        case H_SSID: return "SSID";
        case H_BSSID: return "BSSID";
        case H_SIGNAL: return "Signal";
        case H_ENC: return "Encryption";
        case H_HELPMODE: return "Help mode";
        case H_KIND: return "Device type";
        case H_OS: return "Operating system";
        case H_TITLE: return "Web page title";
        case H_PING: return "Ping";
        case H_OPEN: return "Open on phone";
        case H_SWAP: return "Swap to SquatchWatch";
    }
    return "";
}

static const char* helpBody(int t) {
    switch (t) {
        case H_RANK: return
            "Ragnar's rank rises as the C.H.I.P. maps more of the network.\n"
            "A fun score for how much is discovered - Thrall, Karl, Huscarl,\n"
            "Raider, Berserker, Jarl, Konungr.";
        case H_XP: return
            "Experience points: 10 per device found, 5 per open service.\n"
            "More mapped = higher rank.";
        case H_VILLAGES: return
            "Distinct devices the C.H.I.P. has ever seen on the network.\n"
            "Each 'village' is one host (one IP address).";
        case H_STANDING: return
            "How many of those devices are powered on and responding now.";
        case H_LOOT: return
            "Total open services found across all devices - each is a door\n"
            "a device holds open to talk to other machines.";
        case H_TREASURE: return
            "Named loot - notable services like SSH, a web page, or a file\n"
            "share. Tap a service in a host's detail to learn what it is.";
        case H_SCAN: return
            "Sweeps the whole network now instead of waiting for the timer.\n"
            "Pings every address, then checks common ports on what answers.";
        case H_RESCAN: return
            "Same as Scan now, then refreshes this device list when done.";
        case H_DEEP: return
            "A closer look at THIS device: asks each open service what\n"
            "software/version it runs, and guesses the operating system and\n"
            "web page name. Slower. Only on your own/authorized devices.";
        case H_SURVEY: return
            "Lists the WiFi access points the C.H.I.P. can hear. Passive -\n"
            "it only listens to beacons routers already broadcast.";
        case H_HOST: return
            "A host is one device on the network, identified by its IP\n"
            "address. Tap a host to see what it is and what it has open.";
        case H_PORT: return
            "A port is a numbered doorway. Each open port is a service\n"
            "listening. The number usually tells you what it is.";
        case H_SSH: return
            "Secure Shell - remote command-line login. Common on servers,\n"
            "Pis, and network gear.";
        case H_HTTP: return
            "A web server (unencrypted). Often a router/printer/smart-home\n"
            "admin page. Use OPEN to view it on your phone.";
        case H_HTTPS: return
            "A web server over an encrypted (TLS) connection. Use OPEN to\n"
            "view it on your phone.";
        case H_SMB: return
            "Windows/Samba file & printer sharing. This device offers\n"
            "shared folders on the network.";
        case H_RDP: return
            "Remote Desktop - view/control this computer's desktop remotely.\n"
            "Almost always a Windows PC.";
        case H_DNS: return
            "Turns names into IP addresses. Your router or a Pi-hole box\n"
            "usually runs one.";
        case H_FTP: return
            "An old file-transfer service, often unencrypted. Seen on NAS\n"
            "boxes and cameras.";
        case H_TELNET: return
            "A very old remote login with NO encryption. On your own gear,\n"
            "worth turning off in favor of SSH.";
        case H_VNC: return
            "Cross-platform remote desktop - see/control this device's\n"
            "screen.";
        case H_DB: return
            "A database service (MySQL 3306, PostgreSQL 5432). The device\n"
            "runs a database other machines can connect to.";
        case H_PRINTER: return
            "A network printer's raw print port - this device is a printer.";
        case H_MQTT: return
            "A lightweight messaging service common in smart-home/IoT setups.";
        case H_AP: return
            "A WiFi access point - a router or hotspot broadcasting a\n"
            "network. The C.H.I.P. is only listening, not connecting.";
        case H_SSID: return
            "The network's name - what you see when picking a WiFi to join.\n"
            "'<hidden>' means the router doesn't broadcast it.";
        case H_BSSID: return
            "The hardware (MAC) address of that access point's radio - a\n"
            "unique ID. Tells apart two APs with the same network name.";
        case H_SIGNAL: return
            "How strong the access point is here. From nmcli it's 0-100\n"
            "(higher = stronger); from iw it's dBm (closer to 0 = stronger).";
        case H_ENC: return
            "Whether the network is locked: 'wpa' = password-protected\n"
            "(good), 'wep' = old/weak, 'open' = no password.";
        case H_HELPMODE: return
            "Help mode is ON. Tap a button to learn what it does without\n"
            "firing it; tap data to learn what it means. Tap ? again to\n"
            "turn it off.";
        case H_KIND: return
            "Ragnar's best guess at what this device IS, from its maker\n"
            "(MAC vendor) and which services it has open. A guess, not\n"
            "certain - a deep scan sharpens it.";
        case H_OS: return
            "The operating system, guessed from how the device responds to\n"
            "a deep scan. Blank until you run Deep Scan on it.";
        case H_TITLE: return
            "The title of this device's web page, if it serves one - often\n"
            "names the product (e.g. 'Pi-hole Admin'). From a deep scan.";
        case H_PING: return
            "Sends a few packets and times the round trip. Confirms the\n"
            "device is reachable and shows how fast it responds. 'no reply'\n"
            "means it's blocking pings or is off.";
        case H_OPEN: return
            "Shows a QR code for this device's web page. Scan it with your\n"
            "phone's camera to open the page - handy for router, printer,\n"
            "and smart-home admin screens. Your phone must be on the same\n"
            "WiFi network as the C.H.I.P.";
        case H_SWAP: return
            "Reboots the Tab5 into SquatchWatch (it lives in the other app\n"
            "slot). Tap once to arm, tap again to confirm. To come back to\n"
            "Ragnar, tap the screen when SquatchWatch is starting up.";
    }
    return "";
}

static int svcHelp(int port) {
    switch (port) {
        case 22: return H_SSH;
        case 80: case 8080: return H_HTTP;
        case 443: case 8443: return H_HTTPS;
        case 139: case 445: return H_SMB;
        case 3389: return H_RDP;
        case 53: return H_DNS;
        case 21: return H_FTP;
        case 23: return H_TELNET;
        case 5900: return H_VNC;
        case 3306: case 5432: return H_DB;
        case 9100: return H_PRINTER;
        case 1883: return H_MQTT;
    }
    return H_PORT;
}

// ---- data models ------------------------------------------------------------
struct Face {
    bool ok = false, linked = false;
    String rank = "Thrall", next = "", treasures = "", lastScan = "", op = "idle";
    int level = 1, villages = 0, standing = 0, loot = 0, aps = 0;
    long xp = 0, xpToNext = 0;
    bool scanning = false;
};
static Face face;

#define MAXHOST 64
struct Host {
    String ip, hostname, vendor, state, kind, os, ping, title, svc;
    bool deep; int nports;
};
static Host hosts[MAXHOST];
static int hostCount = 0;

#define MAXAP 64
struct AP { String ssid, bssid, enc; int signal, freq; };
static AP aps[MAXAP];
static int apCount = 0;

// ---- touch regions ----------------------------------------------------------
enum {
    K_NONE = 0, K_TAB_HOME, K_TAB_HOSTS, K_TAB_AIR, K_HELPTOG, K_SCAN, K_RESCAN,
    K_SURVEY, K_DEEP, K_BACK, K_HOSTROW, K_SVCROW, K_APROW, K_PGUP, K_PGDN,
    K_INFO, K_PING, K_OPEN, K_SWAP
};
#define MAXREG 96
struct Region { int16_t x, y, w, h; uint8_t kind; int16_t payload; uint8_t help; };
static Region regs[MAXREG];
static int regN = 0;

static void reg(int x, int y, int w, int h, uint8_t kind, int payload, uint8_t help) {
    if (regN < MAXREG) {
        regs[regN].x = x; regs[regN].y = y; regs[regN].w = w; regs[regN].h = h;
        regs[regN].kind = kind; regs[regN].payload = payload; regs[regN].help = help;
        regN++;
    }
}

// ---- text + widget helpers --------------------------------------------------
static void txt(int x, int y, const String& s, uint16_t c, int size, uint8_t datum) {
    canvas.setTextColor(c);
    canvas.setTextSize(size);
    canvas.setTextDatum((textdatum_t)datum);
    canvas.drawString(s, x, y);
}
#define TL (uint8_t)textdatum_t::top_left
#define TC (uint8_t)textdatum_t::top_center
#define TR (uint8_t)textdatum_t::top_right

static void panel(int x, int y, int w, int h) {
    canvas.fillRoundRect(x, y, w, h, 12, COL_PANEL);
    canvas.drawRoundRect(x, y, w, h, 12, COL_EDGE);
}
static void button(int x, int y, int w, int h, const String& lbl,
                   uint16_t accent, uint8_t kind, uint8_t help) {
    canvas.fillRoundRect(x, y, w, h, 10, accent);
    txt(x + w / 2, y + h / 2 - 12, lbl, COL_BG, 3, TC);
    reg(x, y, w, h, kind, 0, help);
}
static int splitStr(const String& s, char sep, String* out, int maxn) {
    int n = 0, start = 0;
    for (int i = 0; i <= (int)s.length(); i++) {
        if (i == (int)s.length() || s[i] == sep) {
            if (n < maxn) out[n++] = s.substring(start, i);
            start = i + 1;
        }
    }
    return n;
}

// ---- parsing ----------------------------------------------------------------
static String valueFor(const String& body, const char* key) {
    String k = String(key) + "=";
    int at = 0;
    while (at < (int)body.length()) {
        int nl = body.indexOf('\n', at);
        if (nl < 0) nl = body.length();
        if (body.substring(at, nl).startsWith(k))
            return body.substring(at + k.length(), nl);
        at = nl + 1;
    }
    return String();
}
static bool parseFace(const String& body) {
    if (valueFor(body, "ok") != "1") return false;
    face.ok = true; face.linked = true;
    face.rank = valueFor(body, "rank");
    face.level = valueFor(body, "level").toInt();
    face.xp = valueFor(body, "xp").toInt();
    face.xpToNext = valueFor(body, "xp_to_next").toInt();
    face.villages = valueFor(body, "villages").toInt();
    face.standing = valueFor(body, "standing").toInt();
    face.loot = valueFor(body, "loot").toInt();
    face.aps = valueFor(body, "aps").toInt();
    face.next = valueFor(body, "next");
    face.treasures = valueFor(body, "treasures");
    face.lastScan = valueFor(body, "last_scan");
    face.op = valueFor(body, "op");
    face.scanning = valueFor(body, "scanning") == "1";
    if (face.rank.length() == 0) face.rank = "Thrall";
    return true;
}
static void parseHosts(const String& body) {
    hostCount = 0;
    int at = 0;
    while (at < (int)body.length() && hostCount < MAXHOST) {
        int nl = body.indexOf('\n', at);
        if (nl < 0) nl = body.length();
        String line = body.substring(at, nl);
        at = nl + 1;
        if (!line.startsWith("host=")) continue;
        String f[10];
        int n = splitStr(line.substring(5), '|', f, 10);
        if (n < 6) continue;
        Host& h = hosts[hostCount++];
        h.ip = f[0]; h.hostname = f[1]; h.vendor = f[2]; h.state = f[3];
        h.deep = (f[4] == "1");
        h.kind  = (n > 5) ? f[5] : "";
        h.os    = (n > 6) ? f[6] : "";
        h.ping  = (n > 7) ? f[7] : "";
        h.title = (n > 8) ? f[8] : "";
        h.svc   = (n > 9) ? f[9] : "";
        h.nports = 0;
        if (h.svc.length()) {
            h.nports = 1;
            for (int i = 0; i < (int)h.svc.length(); i++)
                if (h.svc[i] == ';') h.nports++;
        }
    }
}
static void parseAps(const String& body) {
    apCount = 0;
    int at = 0;
    while (at < (int)body.length() && apCount < MAXAP) {
        int nl = body.indexOf('\n', at);
        if (nl < 0) nl = body.length();
        String line = body.substring(at, nl);
        at = nl + 1;
        if (!line.startsWith("ap=")) continue;
        String f[5];
        int n = splitStr(line.substring(3), '|', f, 5);
        if (n < 5) continue;
        AP& a = aps[apCount++];
        a.ssid = f[0]; a.bssid = f[1]; a.signal = f[2].toInt();
        a.freq = f[3].toInt(); a.enc = f[4];
    }
}

// Build the best "open this device's web page" URL, or "" if none.
static String webUrlFor(const Host& h) {
    String s[48];
    int n = splitStr(h.svc, ';', s, 48);
    int best = 0;  // prefer plain http (opens cleanly on phones): 80>8080>443>8443
    String url = "";
    for (int i = 0; i < n; i++) {
        int c = s[i].indexOf(':');
        if (c < 0) continue;
        int port = s[i].substring(0, c).toInt();
        if (port == 80 && best < 4) { url = "http://" + h.ip; best = 4; }
        else if (port == 8080 && best < 3) { url = "http://" + h.ip + ":8080"; best = 3; }
        else if (port == 443 && best < 2) { url = "https://" + h.ip; best = 2; }
        else if (port == 8443 && best < 1) { url = "https://" + h.ip + ":8443"; best = 1; }
    }
    return url;
}

// ---- network ----------------------------------------------------------------
static bool httpGet(const String& path, String& out) {
    if (WiFi.status() != WL_CONNECTED) return false;
    HTTPClient http;
    http.setConnectTimeout(4000);
    http.setTimeout(7000);
    if (!http.begin(gBase + path)) return false;
    int code = http.GET();
    bool ok = (code == 200);
    if (ok) out = http.getString();
    http.end();
    return ok;
}
static void fetchFace() { String b; if (httpGet("/face", b)) parseFace(b); else face.ok = false; }
static void fetchHosts() { String b; if (httpGet("/hostlist", b)) parseHosts(b); }
static void fetchAps()  { String b; if (httpGet("/aps", b)) parseAps(b); }
static void sendCmd(const String& op, const String& ip) {
    String dummy, p = "/cmd?op=" + op;
    if (ip.length()) p += "&ip=" + ip;
    httpGet(p, dummy);
}
static void setToast(const String& s) { toast = s; toastUntil = millis() + 4500; }

// Reboot into the other app slot (SquatchWatch). esp_ota_get_next_update_
// partition returns whichever OTA slot we are NOT running from, so no slot
// number is hardcoded and this is symmetric with SquatchWatch's return patch.
static void bootOtherSlot() {
    const esp_partition_t* other = esp_ota_get_next_update_partition(NULL);
    if (other && esp_ota_set_boot_partition(other) == ESP_OK) {
        delay(150);
        esp_restart();
    }
    setToast("swap failed - is SquatchWatch flashed?");
}

// ---- helm -------------------------------------------------------------------
static void drawHelm(int cx, int cy, int level, int R) {
    const int tier = level < 1 ? 1 : (level > 7 ? 7 : level);
    const uint16_t metal = (tier >= 5) ? COL_GOLD : COL_STEEL;
    const uint16_t metalD = (tier >= 5) ? COL_AMBER : COL_STEELD;
    const int hornLen = R / 4 + tier * (R / 8);
    const int hornW = R / 3;
    canvas.fillTriangle(cx - R + 12, cy - R + 40, cx - R - hornW, cy - R - hornLen,
                        cx - R + 30, cy - R + 20, metal);
    canvas.fillTriangle(cx + R - 12, cy - R + 40, cx + R + hornW, cy - R - hornLen,
                        cx + R - 30, cy - R + 20, metal);
    canvas.fillCircle(cx, cy, R, metal);
    canvas.fillRect(cx - R, cy, R * 2, R, metal);
    canvas.fillRect(cx - R, cy - 5, R * 2, 12, metalD);
    canvas.fillRect(cx - 10, cy - 5, 20, R + 24, metalD);
    canvas.fillRect(cx - 55, cy + 24, 40, 20, COL_BG);
    canvas.fillRect(cx + 15, cy + 24, 40, 20, COL_BG);
    const uint16_t eye = face.scanning ? COL_CYAN : COL_RED;
    canvas.fillCircle(cx - 36, cy + 34, 8, eye);
    canvas.fillCircle(cx + 36, cy + 34, 8, eye);
}

// ---- chrome -----------------------------------------------------------------
static void drawNav() {
    canvas.fillRect(0, 0, SCR_W, 72, COL_PANEL);
    canvas.drawFastHLine(0, 72, SCR_W, COL_EDGE);
    const char* names[3] = {"HOME", "HOSTS", "AIRSPACE"};
    uint8_t kinds[3] = {K_TAB_HOME, K_TAB_HOSTS, K_TAB_AIR};
    int tabScreen[3] = {SCR_HOME, SCR_HOSTS, SCR_AIR};
    int x = 0, w = 220;
    for (int i = 0; i < 3; i++) {
        bool on = (screen == tabScreen[i]) || (i == 1 && screen == SCR_DETAIL);
        if (on) canvas.fillRect(x, 0, w, 72, COL_EDGE);
        txt(x + w / 2, 24, names[i], on ? COL_GOLD : COL_DIM, 3, TC);
        reg(x, 0, w, 72, kinds[i], 0, H_NONE);
        x += w;
    }
    uint16_t hc = helpMode ? COL_CYAN : COL_DIM;
    canvas.drawRoundRect(SCR_W - 190, 14, 176, 44, 10, hc);
    txt(SCR_W - 102, 24, helpMode ? "? HELP ON" : "? HELP", hc, 3, TC);
    reg(SCR_W - 190, 14, 176, 44, K_HELPTOG, 0, H_NONE);
}
static void drawStatus() {
    canvas.drawFastHLine(0, SCR_H - 54, SCR_W, COL_EDGE);
    const bool wifi = WiFi.status() == WL_CONNECTED;
    String st = !wifi ? "WIFI DOWN"
              : (face.ok ? (face.scanning ? "SCANNING" : "LINKED")
                         : (face.linked ? "STALE" : "NO AGENT"));
    uint16_t stc = (!wifi || !face.linked) ? COL_RED
                 : (face.scanning ? COL_CYAN : COL_AMBER);
    txt(20, SCR_H - 40, st, stc, 2, TL);
    if (helpMode)
        txt(SCR_W / 2, SCR_H - 40, "HELP ON - tap anything to learn it", COL_CYAN, 2, TC);
    if (toast.length() && millis() < toastUntil)
        txt(SCR_W - 20, SCR_H - 40, toast, COL_GOLD, 2, TR);
    else
        txt(SCR_W - 20, SCR_H - 40, gBase, COL_STEELD, 2, TR);
}

// ---- HOME -------------------------------------------------------------------
static void drawHome() {
    panel(24, 88, 420, 540);
    drawHelm(234, 280, face.level, 130);
    txt(234, 430, face.rank, COL_GOLD, 5, TC);
    reg(24, 88, 420, 300, K_INFO, 0, H_RANK);
    String xpl = face.next.length()
               ? (String(face.xp) + " XP, " + String(face.xpToNext) + " to " + face.next)
               : (String(face.xp) + " XP (max rank)");
    txt(234, 492, xpl, COL_DIM, 2, TC);
    reg(24, 500, 420, 60, K_INFO, 0, H_XP);

    int tx = 470, tw = SCR_W - tx - 24;
    int cw = (tw - 2 * 16) / 3, th = 150;
    const char* cap[3] = {"VILLAGES FOUND", "STILL STANDING", "LOOT"};
    int val[3] = {face.villages, face.standing, face.loot};
    uint16_t ac[3] = {COL_AMBER, COL_CYAN, COL_GOLD};
    int hp[3] = {H_VILLAGES, H_STANDING, H_LOOT};
    for (int i = 0; i < 3; i++) {
        int x = tx + i * (cw + 16);
        panel(x, 88, cw, th);
        canvas.fillRect(x, 88, 7, th, ac[i]);
        txt(x + cw / 2, 108, String(val[i]), COL_PARCH, 6, TC);
        txt(x + cw / 2, th + 48, cap[i], COL_DIM, 2, TC);
        reg(x, 88, cw, th, K_INFO, 0, hp[i]);
    }
    panel(tx, 254, tw, 150);
    txt(tx + 16, 266, "TREASURES", COL_DIM, 2, TL);
    reg(tx + 10, 262, 180, 36, K_INFO, 0, H_TREASURE);
    int chx = tx + 16, chy = 304;
    if (face.treasures.length() == 0) {
        txt(chx, chy, "- none yet -", COL_DIM, 3, TL);
    } else {
        String t[12];
        int n = splitStr(face.treasures, ',', t, 12);
        for (int i = 0; i < n; i++) {
            int cwd = 16 + (int)t[i].length() * 12;
            if (chx + cwd > tx + tw - 16) { chx = tx + 16; chy += 48; }
            if (chy < 254 + 150 - 36) {
                canvas.fillRoundRect(chx, chy, cwd, 38, 8, COL_EDGE);
                txt(chx + 8, chy + 10, t[i], COL_PARCH, 2, TL);
            }
            chx += cwd + 10;
        }
    }
    button(tx, 440, 300, 90, "SCAN NOW", COL_AMBER, K_SCAN, H_SCAN);
    txt(tx + 320, 470, (face.op != "idle" && face.op.length())
        ? ("busy: " + face.op) : "idle", COL_DIM, 2, TL);
    // swap to the SquatchWatch slot (two-tap confirm)
    button(54, 566, 360, 52, "SWAP -> SQUATCHWATCH", COL_EDGE, K_SWAP, H_SWAP);
}

// ---- HOSTS ------------------------------------------------------------------
static const int ROWS_H = 6;
static const int PAGE_Y = 548, PAGE_H = 60;
static void drawHosts() {
    txt(24, 88, "DEVICES ON THE NETWORK", COL_AMBER, 3, TL);
    reg(24, 84, 560, 40, K_INFO, 0, H_HOST);
    button(SCR_W - 260, 80, 236, 56, "RESCAN", COL_AMBER, K_RESCAN, H_RESCAN);

    int y = 150, rh = 56;
    int start = hostPage * ROWS_H;
    for (int i = 0; i < ROWS_H && start + i < hostCount; i++) {
        Host& h = hosts[start + i];
        int ry = y + i * (rh + 6);
        panel(24, ry, SCR_W - 48, rh);
        txt(40, ry + 16, h.ip, COL_PARCH, 3, TL);
        txt(330, ry + 10, h.kind.length() ? h.kind : "device", COL_CYAN, 2, TL);
        txt(330, ry + 32, h.hostname.length() ? h.hostname : h.vendor, COL_DIM, 2, TL);
        if (h.ping.length()) txt(SCR_W - 470, ry + 10, h.ping, COL_GOLD, 2, TL);
        txt(SCR_W - 470, ry + 32, String(h.nports) + " open", COL_DIM, 2, TL);
        if (h.deep) txt(SCR_W - 230, ry + 18, "[deep]", COL_GOLD, 2, TL);
        txt(SCR_W - 110, ry + 16, h.state == "up" ? "UP" : "--",
            h.state == "up" ? COL_AMBER : COL_STEELD, 3, TL);
        reg(24, ry, SCR_W - 48, rh, K_HOSTROW, start + i, H_HOST);
    }
    if (hostCount == 0)
        txt(SCR_W / 2, 320, "No devices yet - tap RESCAN", COL_DIM, 3, TC);
    int pages = (hostCount + ROWS_H - 1) / ROWS_H;
    if (pages > 1) {
        button(24, PAGE_Y, 160, PAGE_H, "< PREV", COL_EDGE, K_PGUP, H_NONE);
        button(200, PAGE_Y, 160, PAGE_H, "NEXT >", COL_EDGE, K_PGDN, H_NONE);
        txt(390, PAGE_Y + 20, "page " + String(hostPage + 1) + "/" + String(pages),
            COL_DIM, 2, TL);
    }
}

// ---- DETAIL -----------------------------------------------------------------
static void drawDetail() {
    if (selHost < 0 || selHost >= hostCount) { screen = SCR_HOSTS; return; }
    Host& h = hosts[selHost];
    button(24, 80, 150, 56, "< BACK", COL_EDGE, K_BACK, H_NONE);

    // identity header
    panel(190, 80, SCR_W - 214, 120);
    txt(210, 90, h.ip, COL_GOLD, 4, TL);
    txt(210, 140, h.kind.length() ? h.kind : "device", COL_CYAN, 3, TL);
    reg(190, 80, (SCR_W - 214) / 2, 120, K_INFO, 0, H_KIND);
    String right = h.hostname.length() ? h.hostname : h.vendor;
    if (h.os.length()) right += "   OS: " + h.os;
    txt(SCR_W - 40, 96, right, COL_DIM, 2, TR);
    if (h.title.length()) txt(SCR_W - 40, 128, "web: " + h.title, COL_PARCH, 2, TR);
    if (h.ping.length()) txt(SCR_W - 40, 160, "ping: " + h.ping, COL_GOLD, 2, TR);
    reg(190 + (SCR_W - 214) / 2, 80, (SCR_W - 214) / 2, 120, K_INFO, 0, H_OS);

    // action row
    button(210, 214, 220, 64, "PING", COL_AMBER, K_PING, H_PING);
    button(446, 214, 260, 64, "OPEN ON PHONE", COL_AMBER, K_OPEN, H_OPEN);
    button(722, 214, 240, 64, "DEEP SCAN", COL_AMBER, K_DEEP, H_DEEP);

    txt(24, 300, h.deep ? "SERVICES (deep-scanned)" : "OPEN SERVICES", COL_AMBER, 3, TL);
    txt(24, 334, "tap a service to learn what it is", COL_DIM, 2, TL);

    String svcs[48];
    int n = splitStr(h.svc, ';', svcs, 48);
    int y = 374, rh = 50, shown = 0;
    for (int i = 0; i < n; i++) {
        if (svcs[i].length() == 0) continue;
        String p[3];
        int pn = splitStr(svcs[i], ':', p, 3);
        if (pn < 1) continue;
        int port = p[0].toInt();
        int ry = y + shown * (rh + 6);
        if (ry > SCR_H - 110) break;
        panel(24, ry, SCR_W - 48, rh);
        txt(40, ry + 13, "port " + p[0], COL_PARCH, 3, TL);
        txt(260, ry + 15, pn > 1 ? p[1] : "", COL_CYAN, 3, TL);
        if (pn > 2 && p[2].length()) txt(620, ry + 15, p[2], COL_DIM, 2, TL);
        txt(SCR_W - 150, ry + 15, "what is this?", COL_GOLD, 2, TL);
        reg(24, ry, SCR_W - 48, rh, K_SVCROW, port, svcHelp(port));
        shown++;
    }
    if (shown == 0)
        txt(SCR_W / 2, 420, "No open services found on this device.", COL_DIM, 3, TC);
}

// ---- AIRSPACE ---------------------------------------------------------------
static const int ROWS_A = 7;
static void drawAir() {
    txt(24, 88, "WIFI AIRSPACE  (" + String(apCount) + " seen)", COL_AMBER, 3, TL);
    button(SCR_W - 300, 80, 276, 56, "SURVEY", COL_AMBER, K_SURVEY, H_SURVEY);
    txt(40, 140, "NETWORK (SSID)", COL_DIM, 2, TL);
    reg(36, 136, 240, 32, K_INFO, 0, H_SSID);
    txt(640, 140, "SIGNAL", COL_DIM, 2, TL);
    reg(636, 136, 150, 32, K_INFO, 0, H_SIGNAL);
    txt(840, 140, "FREQ", COL_DIM, 2, TL);
    txt(1000, 140, "LOCK", COL_DIM, 2, TL);
    reg(996, 136, 150, 32, K_INFO, 0, H_ENC);

    int y = 176, rh = 48;
    int start = apPage * ROWS_A;
    for (int i = 0; i < ROWS_A && start + i < apCount; i++) {
        AP& a = aps[start + i];
        int ry = y + i * (rh + 4);
        panel(24, ry, SCR_W - 48, rh);
        txt(40, ry + 14, a.ssid.length() ? a.ssid : "<hidden>", COL_PARCH, 3, TL);
        txt(640, ry + 16, String(a.signal), COL_CYAN, 3, TL);
        txt(840, ry + 16, a.freq >= 5000 ? "5 GHz" : "2.4 GHz", COL_DIM, 2, TL);
        uint16_t lc = a.enc == "open" ? COL_RED : COL_AMBER;
        txt(1000, ry + 16, a.enc == "open" ? "OPEN" : a.enc, lc, 3, TL);
        reg(24, ry, SCR_W - 48, rh, K_APROW, start + i, H_AP);
    }
    if (apCount == 0)
        txt(SCR_W / 2, 340, "No survey yet - tap SURVEY", COL_DIM, 3, TC);
    int pages = (apCount + ROWS_A - 1) / ROWS_A;
    if (pages > 1) {
        button(24, PAGE_Y, 160, PAGE_H, "< PREV", COL_EDGE, K_PGUP, H_NONE);
        button(200, PAGE_Y, 160, PAGE_H, "NEXT >", COL_EDGE, K_PGDN, H_NONE);
        txt(390, PAGE_Y + 20, "page " + String(apPage + 1) + "/" + String(pages),
            COL_DIM, 2, TL);
    }
}

// ---- overlays (help text, or OPEN QR) ---------------------------------------
static void drawOverlay() {
    if (openUrl.length()) {
        canvas.fillRect(0, 0, SCR_W, SCR_H, COL_BG);
        int w = 560, h = 600, x = (SCR_W - w) / 2, y = (SCR_H - h) / 2;
        panel(x, y, w, h);
        canvas.fillRect(x, y, w, 8, COL_AMBER);
        txt(x + w / 2, y + 28, "Scan to open on your phone", COL_GOLD, 3, TC);
        txt(x + w / 2, y + 70, openUrl, COL_PARCH, 2, TC);
        int q = 360;
        canvas.fillRect(x + (w - q) / 2 - 8, y + 110 - 8, q + 16, q + 16, COL_PARCH);
        canvas.qrcode(openUrl.c_str(), x + (w - q) / 2, y + 110, q, 6);
        txt(x + w / 2, y + h - 44, "tap anywhere to close", COL_CYAN, 2, TC);
        return;
    }
    if (helpOpen == H_NONE) return;
    canvas.fillRect(0, 0, SCR_W, SCR_H, COL_BG);
    int w = 900, h = 440, x = (SCR_W - w) / 2, y = (SCR_H - h) / 2;
    panel(x, y, w, h);
    canvas.fillRect(x, y, w, 8, COL_AMBER);
    txt(x + 32, y + 36, helpTitle(helpOpen), COL_GOLD, 4, TL);
    canvas.drawFastHLine(x + 32, y + 92, w - 64, COL_EDGE);
    String lines[12];
    int n = splitStr(helpBody(helpOpen), '\n', lines, 12);
    for (int i = 0; i < n; i++)
        txt(x + 32, y + 116 + i * 34, lines[i], COL_PARCH, 2, TL);
    txt(x + w / 2, y + h - 44, "tap anywhere to close", COL_CYAN, 2, TC);
}

// ---- render -----------------------------------------------------------------
static void render() {
    regN = 0;
    canvas.fillScreen(COL_BG);
    drawNav();
    if (screen == SCR_HOME) drawHome();
    else if (screen == SCR_HOSTS) drawHosts();
    else if (screen == SCR_DETAIL) drawDetail();
    else if (screen == SCR_AIR) drawAir();
    drawStatus();
    drawOverlay();
    canvas.pushSprite(0, 0);
}

// ---- actions ----------------------------------------------------------------
static void act(uint8_t kind, int payload) {
    switch (kind) {
        case K_TAB_HOME: screen = SCR_HOME; break;
        case K_TAB_HOSTS: screen = SCR_HOSTS; fetchHosts(); hostPage = 0; break;
        case K_TAB_AIR: screen = SCR_AIR; fetchAps(); apPage = 0; break;
        case K_HELPTOG: helpMode = !helpMode; break;
        case K_SCAN: sendCmd("scan_now", ""); setToast("scan started"); break;
        case K_RESCAN: sendCmd("scan_now", ""); setToast("rescanning...");
                       refetchHostsAt = millis() + 8000; break;
        case K_SURVEY: sendCmd("aps", ""); setToast("surveying airspace...");
                       refetchApsAt = millis() + 6000; break;
        case K_DEEP:
            if (selHost >= 0 && selHost < hostCount) {
                sendCmd("deep", hosts[selHost].ip);
                setToast("deep scan started");
                refetchHostsAt = millis() + 12000;
            }
            break;
        case K_PING:
            if (selHost >= 0 && selHost < hostCount) {
                sendCmd("ping", hosts[selHost].ip);
                setToast("pinging...");
                refetchHostsAt = millis() + 4000;
            }
            break;
        case K_OPEN:
            if (selHost >= 0 && selHost < hostCount) {
                String u = webUrlFor(hosts[selHost]);
                if (u.length()) openUrl = u;
                else setToast("no web page on this device");
            }
            break;
        case K_SWAP: {
            static uint32_t armed = 0;
            if (millis() - armed < 3000) { setToast("swapping..."); bootOtherSlot(); }
            else { armed = millis(); setToast("tap SWAP again to boot SquatchWatch"); }
            break;
        }
        case K_BACK: screen = SCR_HOSTS; break;
        case K_HOSTROW: selHost = payload; screen = SCR_DETAIL; break;
        case K_PGUP:
            if (screen == SCR_AIR) { if (apPage > 0) apPage--; }
            else { if (hostPage > 0) hostPage--; }
            break;
        case K_PGDN:
            if (screen == SCR_AIR) { if ((apPage + 1) * ROWS_A < apCount) apPage++; }
            else { if ((hostPage + 1) * ROWS_H < hostCount) hostPage++; }
            break;
        default: break;
    }
}
static void handleTap(int tx, int ty) {
    if (openUrl.length()) { openUrl = ""; return; }
    if (helpOpen != H_NONE) { helpOpen = H_NONE; return; }
    for (int i = 0; i < regN; i++) {
        Region& r = regs[i];
        if (tx >= r.x && tx < r.x + r.w && ty >= r.y && ty < r.y + r.h) {
            bool actionable = (r.kind != K_INFO && r.kind != K_SVCROW &&
                               r.kind != K_APROW);
            if (r.help != H_NONE && (helpMode || !actionable)) helpOpen = r.help;
            else act(r.kind, r.payload);
            return;
        }
    }
}

// ---- wifi + lifecycle -------------------------------------------------------
static void splash(const String& line, uint16_t c) {
    canvas.fillScreen(COL_BG);
    txt(SCR_W / 2, SCR_H / 2 - 70, "RAGNAR", COL_AMBER, 7, TC);
    txt(SCR_W / 2, SCR_H / 2 + 20, line, c, 3, TC);
    canvas.pushSprite(0, 0);
}
static void wifiConnect() {
    if (strlen(RAGNAR_WIFI_SSID) == 0) { splash("No WiFi configured in the build", COL_RED); return; }
    WiFi.mode(WIFI_STA);
    WiFi.begin(RAGNAR_WIFI_SSID, RAGNAR_WIFI_PASS);
    uint32_t t0 = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - t0 < 20000) {
        splash(String("Joining ") + RAGNAR_WIFI_SSID + " ...", COL_CYAN);
        delay(400);
    }
}
void setup() {
    Serial.begin(SERIAL_BAUD);
    delay(300);
    Serial.println("[ragnar] console boot");
    gBase = RAGNAR_URL;
    if (gBase.endsWith("/face")) gBase = gBase.substring(0, gBase.length() - 5);
    display.init();
    display.setRotation(1);
    display.setBrightness(200);
    SCR_W = display.width();
    SCR_H = display.height();
    canvas.setPsram(true);
    canvas.setColorDepth(16);
    canvas.createSprite(SCR_W, SCR_H);
    splash("Raising the warband...", COL_AMBER);
    wifiConnect();
    fetchFace();
    render();
}
void loop() {
    static uint32_t lastPoll = 0, lastX = 0, lastY = 0;
    static bool wasDown = false;
    bool changed = false;
    lgfx::touch_point_t tp;
    int nt = display.getTouch(&tp, 1);
    if (nt > 0) { lastX = tp.x; lastY = tp.y; wasDown = true; }
    else if (wasDown) { wasDown = false; handleTap(lastX, lastY); changed = true; }

    uint32_t now = millis();
    if (now - lastPoll >= RAGNAR_POLL_MS) { lastPoll = now; fetchFace(); changed = true; }
    if (refetchHostsAt && now >= refetchHostsAt) { refetchHostsAt = 0; fetchHosts(); changed = true; }
    if (refetchApsAt && now >= refetchApsAt) { refetchApsAt = 0; fetchAps(); changed = true; }
    if (toast.length() && now >= toastUntil) { toast = ""; changed = true; }
    if (changed) render();
    delay(30);
}

#endif  // RAGNAR
