#pragma once
#include <ArduinoOTA.h>
#include <Preferences.h>
#include <esp32/rom/crc.h>
#include <memory>
#if __has_include("ota_local.h")
#include "ota_local.h"
#endif

// Only called from the TFT OTA page. Wi-Fi credentials stay in a separate
// NVS namespace. The temporary upload password is never sent over Serial.
namespace ota {
struct Network {
  char ssid[33];
  char pass[64];
};
static Network network{};
static std::unique_ptr<ArduinoOTAClass> server;
static char code[13];
static uint32_t opened, attempt;
static int progress;
static bool failed;
static const IPAddress fixedIP(192,168,55,109);
static const IPAddress gateway(192,168,55,1);

// Local bootstrap image only. Normal builds get the network from NVS.
inline void seedNetwork() {
#if __has_include("../.pio/crema_seed.h")
  static const Network seed =
#include "../.pio/crema_seed.h"
  ;
  Preferences prefs;
  if (!prefs.begin("crema-net",false)) return;
  if (!prefs.isKey("wifi")) {
    bool ok = prefs.putBytes("wifi",&seed,sizeof(seed))==sizeof(seed);
    Serial.println(ok ? "CREMA WIFI SAVED" : "CREMA WIFI SAVE FAILED");
  }
  prefs.end();
#endif
}

// Receive one CRC-checked configuration line from crema.py, even if split
// across sensor refreshes. Discard incomplete or oversized lines.
inline bool provision() {
  static char line[110];
  static size_t n = 0;
  while (Serial.available()) {
    char ch = Serial.read();
    if (ch != '\n') {
      if (n < sizeof(line)) line[n++] = ch;
      continue;
    }
    size_t len = n;
    n = 0;
    if (len < 12 || len >= sizeof(line) || line[0]!='W' || line[9]!=':') continue;
    line[len] = 0;
    line[9] = 0;
    char *ssid = line+10;
    uint32_t crc = crc32_le(0, (const uint8_t*)ssid, len-10);
    if (crc != strtoul(line+1, nullptr, 16)) continue;
    char *pass = strchr(ssid, '\t');
    if (!pass) continue;
    *pass++ = 0;
    if (!*ssid || strlen(ssid)>32 || strlen(pass)<8 || strlen(pass)>63) continue;
    Network next{};
    strcpy(next.ssid,ssid);
    strcpy(next.pass,pass);
    memset(line,0,sizeof(line));
    Preferences prefs;
    if (!prefs.begin("crema-net",false)) return false;
    bool ok = prefs.putBytes("wifi",&next,sizeof(next))==sizeof(next);
    prefs.end();
    if (!ok) return false;
    network = next;
    Serial.println("CREMA WIFI SAVED");
    return true;
  }
  return false;
}

inline void close() {
  if (server) {
    server->end();
    server.reset();
  }
  WiFi.mode(WIFI_OFF);
  memset(code,0,sizeof(code));
}

inline void connect() {
  attempt = millis();
  Serial.printf("OTA: enabling Wi-Fi, heap=%u largest=%u\n",
                ESP.getFreeHeap(), ESP.getMaxAllocHeap());
  Serial.flush();
  WiFi.persistent(false);
  if (!WiFi.mode(WIFI_STA)) {
    Serial.println("OTA: STA init failed");
    return;
  }
  // Only the home LAN has this subnet. Keep DHCP for other provisioned SSIDs.
  const bool home = strcmp(network.ssid,"T5")==0;
  const IPAddress zero(0,0,0,0);
  if (!WiFi.config(home ? fixedIP : zero, home ? gateway : zero,
                   home ? IPAddress(255,255,255,0) : zero, home ? gateway : zero)) {
    Serial.println("OTA: IP configuration failed");
    return;
  }
  Serial.printf("OTA: STA started, heap=%u\n", ESP.getFreeHeap());
  Serial.flush();
  auto result = WiFi.begin(network.ssid, network.pass);
  Serial.printf("OTA: Wi-Fi begin status=%d\n", int(result));
}

inline void open() {
  Preferences prefs;
  if (prefs.begin("crema-net",true)) {
    if (prefs.getBytesLength("wifi")==sizeof(network))
      prefs.getBytes("wifi",&network,sizeof(network));
    prefs.end();
  }
  opened = millis();
  progress = -1;
  failed = false;
  if (network.ssid[0]) connect();
}

inline void receive(void (*lock)(), void (*draw)(int)) {
  if (provision()) {
    close();
    opened = millis();
    failed = false;
    progress = -1;
    connect();
  }
  if (!network.ssid[0]) return;
  if (WiFi.status()!=WL_CONNECTED) {
    if (server) close();
    if (millis()-attempt>20000) connect();
    return;
  }
  if (!server) {
    Serial.printf("OTA: connected, heap=%u\n", ESP.getFreeHeap());
    server.reset(new ArduinoOTAClass);
    server->setMdnsEnabled(false);
#ifdef CREMA_OTA_KEY
    static_assert(sizeof(CREMA_OTA_KEY)==33, "Invalid OTA key");
    server->setPassword(CREMA_OTA_KEY);
#else
    snprintf(code,sizeof(code),"%08X%04X",unsigned(esp_random()),unsigned(esp_random()&0xffff));
    server->setPassword(code);
#endif
    server->setPort(3232);
    server->onStart([lock](){ lock(); failed=false; progress=0; });
    server->onProgress([draw](unsigned done, unsigned total){
      int percent = total ? 100ULL * done / total : 0;
      if (percent != progress || !done) draw(progress = percent);
    });
    server->onEnd([draw](){ draw(100); });
    server->onError([lock](ota_error_t err){
      lock();
      failed=true;
      progress=-1;
      Serial.printf("OTA error %d\n", int(err));
    });
    server->begin();
  }
  server->handle();
}
} // namespace ota
