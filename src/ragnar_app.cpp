// Ragnar console for the M5Stack Tab5 (ESP32-P4) — the "face" + control head
// of the C.H.I.P. + Tab5 Bjorn/Ragnar cyberdeck.
//
// Three touch screens — HOME (the saga face), HOSTS (devices + drill-in),
// AIRSPACE (WiFi survey) — with buttons wired to the C.H.I.P. agent's command
// channel (scan now / deep-scan a host / survey APs), and a HELP ("?") mode
// that explains every term, port, service and control in plain English.
//
// Scope: authorized recon only — discovery, inventory, passive WiFi survey.
// No attacks. Talks to the Ragnar agent over HTTP on your own/authorized LAN.
//
// SAFETY: panel + power + the C6 radio come up through M5GFX exactly as the
// SquatchWatch Tab5 build does (M5GFX programs the PI4IO expanders that gate
// the panel and the battery charger), so charging and the P4<->C6 link are
// untouched. Its own app in its own build; the SquatchWatch flasher restores
// the Tab5 anytime.
//
// Built only under -DRAGNAR (the [env:tab5-ragnar] build); compiles to nothing
// elsewhere so it can live in src/ beside SquatchWatch's main.cpp.
#if defined(RAGNAR)

#include <Arduino.h>
#include <M5GFX.h>
#include <WiFi.h>
#include <HTTPClient.h>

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

static M5GFX    display;
static M5Canvas canvas(&display);
static int SCR_W = 1280, SCR_H = 720;
static String gBase = "";              // http://ip:port  (RAGNAR_URL minus /face)

// ---- screens ---------------------------------------------------------------
enum { SCR_HOME = 0, SCR_HOSTS, SCR_DETAIL, SCR_AIR };
static int  screen = SCR_HOME;
static bool helpMode = false;
static int  hostPage = 0, apPage = 0;
static int  selHost = 0;
static uint32_t refetchHostsAt = 0, refetchApsAt = 0;
static String toast = "";
static uint32_t toastUntil = 0;

// ---- help topics ------------------------------------------------------------
enum {
    H_NONE = 0, H_RANK, H_XP, H_VILLAGES, H_STANDING, H_LOOT, H_TREASURE,
    H_SCAN, H_RESCAN, H_DEEP, H_SURVEY, H_HOST, H_PORT, H_SSH, H_HTTP, H_HTTPS,
    H_SMB, H_RDP, H_DNS, H_FTP, H_TELNET, H_VNC, H_DB, H_PRINTER, H_MQTT,
    H_AP, H_SSID, H_BSSID, H_SIGNAL, H_ENC, H_HELPMODE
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
    }
    return "";
}

static const char* helpBody(int t) {
    switch (t) {
        case H_RANK: return
            "Ragnar's rank rises as the C.H.I.P. maps more of the network.\n"
            "It is just a fun score for how much has been discovered -\n"
            "Thrall, Karl, Huscarl, Raider, Berserker, Jarl, Konungr.";
        case H_XP: return
            "Experience points. Earned for every device found (10 each)\n"
            "and every open service found (5 each). More mapped = higher rank.";
        case H_VILLAGES: return
            "The number of distinct devices the C.H.I.P. has ever seen on\n"
            "the network - computers, phones, printers, the router, etc.\n"
            "Each 'village' is one host (one IP address).";
        case H_STANDING: return
            "How many of those devices are powered on and responding right\n"
            "now. A device that was seen before but is off shows as found\n"
            "but not standing.";
        case H_LOOT: return
            "The total number of open 'services' found across all devices.\n"
            "An open service is a door a device is holding open to talk to\n"
            "other machines (see Port / service).";
        case H_TREASURE: return
            "Named loot - notable services worth recognizing, like an SSH\n"
            "login, a web page, or a file share. Tap a service in a host's\n"
            "detail to learn what it is.";
        case H_SCAN: return
            "Tells the C.H.I.P. to sweep the whole network right now instead\n"
            "of waiting for its 15-minute timer. It pings every address,\n"
            "then checks common ports on whatever answers.";
        case H_RESCAN: return
            "Same as Scan now, then refreshes this device list when the\n"
            "sweep finishes. Use it after plugging in something new.";
        case H_DEEP: return
            "Runs a closer scan of just THIS device - it asks each open\n"
            "service what software and version it is running. Slower, but\n"
            "it turns 'http' into e.g. 'lighttpd 1.4'. Only do this on your\n"
            "own or authorized devices.";
        case H_SURVEY: return
            "Lists the WiFi access points the C.H.I.P. can hear. This is\n"
            "passive - it just listens for the beacons every router already\n"
            "broadcasts - so it is fine to do anywhere.";
        case H_HOST: return
            "A host is one device on the network, identified by its IP\n"
            "address (like 192.168.0.42). Tap a host to see which services\n"
            "it has open and learn what each one does.";
        case H_PORT: return
            "A port is a numbered doorway on a device. Each open port is a\n"
            "service listening for connections. The number usually tells you\n"
            "what it is (22=SSH, 80=web, 445=file share, and so on).";
        case H_SSH: return
            "Secure Shell. A remote-login service - it lets someone with the\n"
            "right credentials open a command line on this device over the\n"
            "network. Common on servers, Pis, and network gear.";
        case H_HTTP: return
            "A web server, unencrypted. This device is serving web pages -\n"
            "often a router admin page, a printer page, or a smart-home UI.\n"
            "Open http://<its-ip> in a browser to see it.";
        case H_HTTPS: return
            "A web server over an encrypted (TLS) connection. Same idea as\n"
            "HTTP but traffic is protected. Open https://<its-ip> to view.";
        case H_SMB: return
            "Windows-style file and printer sharing (also Samba on Linux/\n"
            "NAS boxes). Seeing it open means this device offers shared\n"
            "folders on the network.";
        case H_RDP: return
            "Remote Desktop. Lets someone view and control this computer's\n"
            "full graphical desktop remotely. Almost always a Windows PC.";
        case H_DNS: return
            "The service that turns names (example.com) into IP addresses.\n"
            "Your router or a Pi-hole-style box usually runs one.";
        case H_FTP: return
            "An old file-transfer service. Still seen on NAS boxes, cameras,\n"
            "and older gear. Usually unencrypted, so treat it with care.";
        case H_TELNET: return
            "A very old remote-login service with NO encryption. If you see\n"
            "it on your own gear, it is worth turning off in favor of SSH.";
        case H_VNC: return
            "Another remote-desktop service, cross-platform. Lets someone\n"
            "see and control this device's screen.";
        case H_DB: return
            "A database service (e.g. MySQL 3306, PostgreSQL 5432). The\n"
            "device is running a database other machines can connect to.";
        case H_PRINTER: return
            "A network printer's raw print port. This device is a printer\n"
            "(or a print server).";
        case H_MQTT: return
            "A lightweight messaging service common in smart-home and IoT\n"
            "setups - sensors and devices publish little messages to it.";
        case H_AP: return
            "A WiFi access point - a router or hotspot broadcasting a\n"
            "network. The C.H.I.P. is only listening to the beacons it sends\n"
            "out; it is not connecting to or touching it.";
        case H_SSID: return
            "The network's name - the text you see when you pick a WiFi to\n"
            "join. '<hidden>' means the router is set not to broadcast it.";
        case H_BSSID: return
            "The hardware (MAC) address of that access point's radio -\n"
            "a unique ID like AC:9E:17:00:00:01. Useful to tell apart two\n"
            "access points sharing the same network name.";
        case H_SIGNAL: return
            "How strong that access point is where the C.H.I.P. sits. From\n"
            "nmcli it is 0-100 (higher = closer/stronger); from iw it is in\n"
            "dBm (closer to 0 = stronger, e.g. -40 beats -80).";
        case H_ENC: return
            "Whether the network is locked. 'wpa' = password-protected\n"
            "(normal and good), 'wep' = old and weak, 'open' = no password.";
        case H_HELPMODE: return
            "Help mode is ON. Tap any button to learn what it does without\n"
            "triggering it, or tap data to learn what it means. Tap the ?\n"
            "again to turn it off and use the buttons normally.";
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
struct Host { String ip, hostname, vendor, state, svc; bool deep; int nports; };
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
    K_INFO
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

// ---- text helpers -----------------------------------------------------------
static void txt(int x, int y, const String& s, uint16_t c, int size, uint8_t datum) {
    canvas.setTextColor(c);
    canvas.setTextSize(size);
    canvas.setTextDatum((textdatum_t)datum);
    canvas.drawString(s, x, y);
}
#define TL (uint8_t)textdatum_t::top_left
#define TC (uint8_t)textdatum_t::top_center
#define TR (uint8_t)textdatum_t::top_right
#define ML (uint8_t)textdatum_t::middle_left

static void panel(int x, int y, int w, int h) {
    canvas.fillRoundRect(x, y, w, h, 12, COL_PANEL);
    canvas.drawRoundRect(x, y, w, h, 12, COL_EDGE);
}

// Draw a button and register it. In help mode its tap explains it (help),
// otherwise it fires its action (kind).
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
        String f[6];
        int n = splitStr(line.substring(5), '|', f, 6);
        if (n < 5) continue;
        Host& h = hosts[hostCount++];
        h.ip = f[0]; h.hostname = f[1]; h.vendor = f[2]; h.state = f[3];
        h.deep = (n > 4 && f[4] == "1");
        h.svc = (n > 5) ? f[5] : "";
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

static void fetchFace() {
    String b;
    if (httpGet("/face", b)) parseFace(b);
    else face.ok = false;
}
static void fetchHosts() {
    String b;
    if (httpGet("/hostlist", b)) parseHosts(b);
}
static void fetchAps() {
    String b;
    if (httpGet("/aps", b)) parseAps(b);
}
static void sendCmd(const String& op, const String& ip) {
    String dummy, p = "/cmd?op=" + op;
    if (ip.length()) p += "&ip=" + ip;
    httpGet(p, dummy);
}
static void setToast(const String& s) { toast = s; toastUntil = millis() + 4000; }

// ---- the Viking helm --------------------------------------------------------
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

// ---- chrome (nav + status) --------------------------------------------------
static void drawNav() {
    canvas.fillRect(0, 0, SCR_W, 72, COL_PANEL);
    canvas.drawFastHLine(0, 72, SCR_W, COL_EDGE);
    const char* names[3] = {"HOME", "HOSTS", "AIRSPACE"};
    uint8_t kinds[3] = {K_TAB_HOME, K_TAB_HOSTS, K_TAB_AIR};
    int tabScreen[3] = {SCR_HOME, SCR_HOSTS, SCR_AIR};
    int x = 0, w = 220;
    for (int i = 0; i < 3; i++) {
        bool on = (screen == tabScreen[i]) ||
                  (i == 1 && screen == SCR_DETAIL);
        if (on) canvas.fillRect(x, 0, w, 72, COL_EDGE);
        txt(x + w / 2, 24, names[i], on ? COL_GOLD : COL_DIM, 3, TC);
        reg(x, 0, w, 72, kinds[i], 0, H_NONE);
        x += w;
    }
    // help toggle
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
    // XP line
    String xpl = face.next.length()
               ? (String(face.xp) + " XP, " + String(face.xpToNext) + " to " + face.next)
               : (String(face.xp) + " XP (max rank)");
    txt(234, 492, xpl, COL_DIM, 2, TC);
    reg(24, 500, 420, 60, K_INFO, 0, H_XP);

    // stat tiles (each explains itself)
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
    // treasures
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
    // SCAN NOW button
    button(tx, 440, 300, 90, "SCAN NOW", COL_AMBER, K_SCAN, H_SCAN);
    txt(tx + 320, 470, face.op != "idle" && face.op.length()
        ? ("busy: " + face.op) : "idle", COL_DIM, 2, TL);
}

// ---- HOSTS ------------------------------------------------------------------
static const int ROWS_H = 6;
static const int PAGE_Y = 548, PAGE_H = 60;   // pager sits clear below the rows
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
        txt(330, ry + 18, h.hostname.length() ? h.hostname : h.vendor, COL_DIM, 2, TL);
        txt(SCR_W - 420, ry + 18, String(h.nports) + " open", COL_CYAN, 2, TL);
        if (h.deep) txt(SCR_W - 240, ry + 18, "[deep]", COL_GOLD, 2, TL);
        txt(SCR_W - 110, ry + 16, h.state == "up" ? "UP" : "--",
            h.state == "up" ? COL_AMBER : COL_STEELD, 3, TL);
        reg(24, ry, SCR_W - 48, rh, K_HOSTROW, start + i, H_HOST);
    }
    if (hostCount == 0)
        txt(SCR_W / 2, 320, "No devices yet - tap RESCAN", COL_DIM, 3, TC);
    // paging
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
    txt(200, 90, h.ip, COL_GOLD, 4, TL);
    txt(200, 136, (h.hostname.length() ? h.hostname : "(no name)") +
        "   " + h.vendor, COL_DIM, 2, TL);
    button(SCR_W - 300, 80, 276, 56, "DEEP SCAN", COL_AMBER, K_DEEP, H_DEEP);

    txt(24, 180, h.deep ? "SERVICES (deep-scanned)" : "OPEN SERVICES", COL_AMBER, 3, TL);
    txt(24, 214, "tap a service to learn what it is", COL_DIM, 2, TL);

    String svcs[48];
    int n = splitStr(h.svc, ';', svcs, 48);
    int y = 252, rh = 52;
    int shown = 0;
    for (int i = 0; i < n; i++) {
        if (svcs[i].length() == 0) continue;
        String p[3];
        int pn = splitStr(svcs[i], ':', p, 3);
        if (pn < 1) continue;
        int port = p[0].toInt();
        int ry = y + shown * (rh + 6);
        if (ry > SCR_H - 110) break;
        panel(24, ry, SCR_W - 48, rh);
        txt(40, ry + 14, "port " + p[0], COL_PARCH, 3, TL);
        txt(260, ry + 16, pn > 1 ? p[1] : "", COL_CYAN, 3, TL);
        if (pn > 2 && p[2].length())
            txt(640, ry + 16, p[2], COL_DIM, 2, TL);
        txt(SCR_W - 150, ry + 16, "what is this?", COL_GOLD, 2, TL);
        reg(24, ry, SCR_W - 48, rh, K_SVCROW, port, svcHelp(port));
        shown++;
    }
    if (shown == 0)
        txt(SCR_W / 2, 320, "No open services found on this device.", COL_DIM, 3, TC);
}

// ---- AIRSPACE ---------------------------------------------------------------
static const int ROWS_A = 7;
static void drawAir() {
    txt(24, 88, "WIFI AIRSPACE  (" + String(apCount) + " seen)", COL_AMBER, 3, TL);
    button(SCR_W - 300, 80, 276, 56, "SURVEY", COL_AMBER, K_SURVEY, H_SURVEY);
    // header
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

// ---- help overlay -----------------------------------------------------------
static void drawOverlay() {
    if (helpOpen == H_NONE) return;
    canvas.fillRect(0, 0, SCR_W, SCR_H, COL_BG);   // simple opaque backdrop
    int w = 900, h = 440, x = (SCR_W - w) / 2, y = (SCR_H - h) / 2;
    panel(x, y, w, h);
    canvas.fillRect(x, y, w, 8, COL_AMBER);
    txt(x + 32, y + 36, helpTitle(helpOpen), COL_GOLD, 4, TL);
    canvas.drawFastHLine(x + 32, y + 92, w - 64, COL_EDGE);
    String body = helpBody(helpOpen);
    String lines[12];
    int n = splitStr(body, '\n', lines, 12);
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

// ---- tap handling -----------------------------------------------------------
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
                refetchHostsAt = millis() + 9000;
            }
            break;
        case K_BACK: screen = SCR_HOSTS; break;
        case K_HOSTROW: selHost = payload; screen = SCR_DETAIL; break;
        case K_PGUP:
            if (screen == SCR_AIR) { if (apPage > 0) apPage--; }
            else { if (hostPage > 0) hostPage--; }
            break;
        case K_PGDN:
            if (screen == SCR_AIR) {
                if ((apPage + 1) * ROWS_A < apCount) apPage++;
            } else {
                if ((hostPage + 1) * ROWS_H < hostCount) hostPage++;
            }
            break;
        default: break;
    }
}

static void handleTap(int tx, int ty) {
    if (helpOpen != H_NONE) { helpOpen = H_NONE; return; }   // any tap closes help
    for (int i = 0; i < regN; i++) {
        Region& r = regs[i];
        if (tx >= r.x && tx < r.x + r.w && ty >= r.y && ty < r.y + r.h) {
            bool actionable = (r.kind != K_INFO && r.kind != K_SVCROW &&
                               r.kind != K_APROW);
            if (r.help != H_NONE && (helpMode || !actionable)) {
                helpOpen = r.help;           // explain it
            } else {
                act(r.kind, r.payload);      // do it
            }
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
    if (strlen(RAGNAR_WIFI_SSID) == 0) {
        splash("No WiFi configured in the build", COL_RED);
        return;
    }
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
    else if (wasDown) {
        wasDown = false;
        handleTap(lastX, lastY);
        changed = true;
    }

    uint32_t now = millis();
    if (now - lastPoll >= RAGNAR_POLL_MS) {
        lastPoll = now;
        fetchFace();
        changed = true;
    }
    if (refetchHostsAt && now >= refetchHostsAt) {
        refetchHostsAt = 0; fetchHosts(); changed = true;
    }
    if (refetchApsAt && now >= refetchApsAt) {
        refetchApsAt = 0; fetchAps(); changed = true;
    }
    if (toast.length() && now >= toastUntil) { toast = ""; changed = true; }

    if (changed) render();
    delay(30);
}

#endif  // RAGNAR
