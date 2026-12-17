#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <ESP8266HTTPClient.h>
#include <ESP8266httpUpdate.h>
#include <WiFiClientSecureBearSSL.h>
#include <WebSocketsClient.h>
#include <ArduinoJson.h>
#include <DHT11.h>
#include <LittleFS.h>
#include <string.h>

#define KELEMBAPAN A0
#define CONFIG_FILE "/database.json"
#define FIRMWARE_VERSION 1 // Samakan dengan versi firmware di Master Device

StaticJsonDocument<1024> config;
DHT11 dht11(4);

#define MOISTURE_RAW_MIN 200
#define MOISTURE_RAW_MAX 900

// ==========================================
// KONFIGURASI WIFI & SERVER API
// ==========================================
const char* ssid     = "Anerira";
const char* password = "naylatools.com";

// Host & Port Backend Go (Plain HTTP / WS non-SSL)
const char* ws_host  = "ws.poradaan.com"; // HANYA IP / HOSTNAME SAJA, JANGAN pakai "http://"
const int   ws_port  = 80;
const char* static_token = "eyJhbGciOiJIUzI1NiIsInR5cCI6IkpXVCJ9.eyJ1c2VyX2lkIjoxLCJ1c2VyX25hbWUiOiJFU1A4MjY2X1RpbWJhbmdhbiIsImxva2FzaV9pZCI6MSwicGVydXNhaGFhbl9pZCI6IjEiLCJuYW1hX3BlcnVzYWhhYW4iOiJOYXlsYVRvb2xzIiwiZW1haWwiOiJoZXJ1LnByYXNldGlAZ21haWwuY29tIiwibmFtYV9kYXRhYmFzZSI6ImVuY19MNXp0eTZ4ZXJHSW5wQzJfcS1HS1YzSFZjaVBXZXpNYnlkY0RGWHdUcy1RRlR3b3EteFdCTTBwVCIsImlhdCI6MTc5NDA4Njg4MH0.eKFxhThlvxkXClczMLzgLTvVJnDAAYEZpEJwYtPIynQ";

// const char* ws_host  = "192.168.1.13"; // HANYA IP / HOSTNAME SAJA, JANGAN pakai "http://"
// const int   ws_port  = 3003;

// Static Token yang digenerate dari Menu Tools (ESP8266 / IoT Token)
// const char* static_token = "eyJhbGciOiJIUzI1NiIsInR5cCI6IkpXVCJ9.eyJ1c2VyX2lkIjoxLCJ1c2VyX25hbWUiOiJFU1A4MjY2X1RpbWJhbmdhbiIsImxva2FzaV9pZCI6MSwicGVydXNhaGFhbl9pZCI6IjEiLCJuYW1hX3BlcnVzYWhhYW4iOiJOYXlsYVRvb2xzIiwiZW1haWwiOiJoZXJ1LnByYXNldGlAZ21haWwuY29tIiwibmFtYV9kYXRhYmFzZSI6ImVuY19vVXFEcG1iWjl2NnZqUG05VjhWVVRrTU9Qc0F5TkNxTFgzSWtENUtydE5ud2xUckh6R0kzYUNQeCIsImlhdCI6MTc5NDAxMzI3Mn0.P900IPGy8l-uATHYa3qBMxujgNKn8U03bM3jl4TzNrw";

WebSocketsClient webSocket;
ESP8266WebServer configServer(80);
String wifiSSID = ssid;
String wifiPassword = password;
String staticToken = static_token;
String wsHost = ws_host;
uint16_t wsPort = ws_port;
bool configStorageReady = false;
bool configServerStarted = false;
bool accessPointStarted = false;
bool webSocketStarted = false;
bool restartPending = false;
unsigned long restartAt = 0;
unsigned long webSocketFallbackAt = 0;
String accessPointPassword;

bool saveConfig();
bool loadConfig();
bool connectToWiFi();
void webSocketEvent(WStype_t type, uint8_t* payload, size_t length);
void beginWebSocket();
void startAccessPoint();
void handleConfigurationPage();
void handleConfigurationSave();

void setDefaultConfig() {
  config.clear();
  config["token"] = static_token;
  config["wifissid"] = ssid;
  config["wifipwd"] = password;
  config["wshost"] = ws_host;
  config["wsport"] = ws_port;
}

bool saveConfig() {
  if (!configStorageReady) return false;

  config["token"] = staticToken;
  config["wifissid"] = wifiSSID;
  config["wifipwd"] = wifiPassword;
  config["wshost"] = wsHost;
  config["wsport"] = wsPort;
  if (config.overflowed()) {
    Serial.println("[FS] Konfigurasi terlalu besar untuk disimpan");
    return false;
  }

  File configFile = LittleFS.open(CONFIG_FILE, "w");
  if (!configFile) {
    Serial.println("[FS] Gagal membuka file konfigurasi untuk ditulis");
    return false;
  }
  size_t expectedBytes = measureJson(config);
  size_t bytesWritten = serializeJson(config, configFile);
  size_t newlineBytes = configFile.println();
  configFile.close();
  return bytesWritten == expectedBytes && newlineBytes > 0;
}

bool loadConfig() {
  if (!LittleFS.begin()) {
    Serial.println("[FS] Gagal mount LittleFS; konfigurasi tidak dapat dimuat");
    configStorageReady = false;
    return false;
  }
  configStorageReady = true;

  bool shouldSave = false;
  File configFile = LittleFS.open(CONFIG_FILE, "r");
  if (!configFile) {
    if (LittleFS.exists(CONFIG_FILE)) {
      Serial.println("[FS] File konfigurasi ada tetapi gagal dibuka");
      return false;
    }
    setDefaultConfig();
    shouldSave = true;
  } else {
    DeserializationError error = deserializeJson(config, configFile);
    configFile.close();
    if (error || !config.is<JsonObject>()) {
      Serial.printf("[FS] JSON konfigurasi tidak valid: %s\n", error.c_str());
      setDefaultConfig();
      shouldSave = true;
    }
  }

  if (!config["token"].is<const char*>()) {
    config["token"] = static_token;
    shouldSave = true;
  }
  if (!config["wifissid"].is<const char*>()) {
    config["wifissid"] = ssid;
    shouldSave = true;
  }
  if (!config["wifipwd"].is<const char*>()) {
    config["wifipwd"] = password;
    shouldSave = true;
  }
  if (!config["wshost"].is<const char*>() || config["wshost"].as<String>().length() == 0) {
    config["wshost"] = ws_host;
    shouldSave = true;
  }
  if (!config["wsport"].is<int>() || config["wsport"].as<int>() < 1 || config["wsport"].as<int>() > 65535) {
    config["wsport"] = ws_port;
    shouldSave = true;
  }

  wifiSSID = config["wifissid"].as<String>();
  wifiPassword = config["wifipwd"].as<String>();
  staticToken = config["token"].as<String>();
  wsHost = config["wshost"].as<String>();
  wsPort = config["wsport"].as<uint16_t>();
  if (shouldSave && !saveConfig()) {
    Serial.println("[FS] Gagal membuat atau memperbaiki file konfigurasi");
    return false;
  }
  Serial.printf("[CONFIG] SSID: %s | WS: %s:%u\n", wifiSSID.c_str(), wsHost.c_str(), wsPort);
  return true;
}

String escapeHtml(const String& value) {
  String escaped;
  escaped.reserve(value.length());
  for (size_t i = 0; i < value.length(); i++) {
    switch (value[i]) {
      case '&': escaped += F("&amp;"); break;
      case '<': escaped += F("&lt;"); break;
      case '>': escaped += F("&gt;"); break;
      case '"': escaped += F("&quot;"); break;
      case '\'': escaped += F("&#39;"); break;
      default: escaped += value[i]; break;
    }
  }
  return escaped;
}

bool authenticateConfigRequest() {
  if (configServer.authenticate("admin", accessPointPassword.c_str())) return true;
  configServer.requestAuthentication(BASIC_AUTH, "Poradaan Dryer Config");
  return false;
}

bool connectToWiFi() {
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.persistent(false);
  WiFi.begin(wifiSSID.c_str(), wifiPassword.c_str());
  Serial.printf("[WiFi] Menghubungkan ke %s", wifiSSID.c_str());
  unsigned long startedAt = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - startedAt < 30000) {
    delay(500);
    Serial.print(".");
    yield();
  }
  if (WiFi.status() != WL_CONNECTED) {
    Serial.printf("\n[WiFi] Gagal terhubung (status=%d)\n", WiFi.status());
    return false;
  }
  Serial.printf("\n[WiFi] Terhubung! IP ESP: %s\n", WiFi.localIP().toString().c_str());
  return true;
}

void handleConfigurationPage() {
  if (!authenticateConfigRequest()) return;

  String page = F(
    "<!doctype html><html lang='id'><meta charset='utf-8'>"
    "<meta name='viewport' content='width=device-width,initial-scale=1'>"
    "<title>Konfigurasi Dryer</title><style>body{font:16px sans-serif;max-width:560px;"
    "margin:32px auto;padding:0 16px}label{display:block;margin:16px 0 6px}"
    "input{box-sizing:border-box;width:100%;padding:10px}button{margin-top:20px;padding:12px;width:100%}"
    ".hint{color:#555;font-size:14px}</style><h2>Konfigurasi Poradaan Dryer</h2>"
    "<p>Perubahan disimpan ke LittleFS dan perangkat akan restart.</p><form method='post' action='/save'>"
    "<label>SSID WiFi</label><input name='wifissid' maxlength='32' required value='"
  );
  page += escapeHtml(wifiSSID);
  page += F(
    "'><label>Password WiFi</label><input type='password' name='wifipwd' maxlength='63' "
    "placeholder='Kosongkan jika tidak diubah'><label><input type='checkbox' name='clear_wifi_password' "
    "value='yes' style='width:auto'> Hapus password (untuk WiFi terbuka)</label>"
    "<label>Host/IP WebSocket</label><input name='wshost' maxlength='253' required value='"
  );
  page += escapeHtml(wsHost);
  page += F(
    "'><label>Port WebSocket</label><input type='number' name='wsport' min='1' max='65535' required value='"
  );
  page += String(wsPort);
  page += F(
    "'><label>Token device</label><input type='password' name='token' placeholder='Kosongkan jika tidak diubah'>"
    "<button type='submit'>Simpan dan restart</button></form><p class='hint'>Login admin memakai password AP "
    "yang tercetak di Serial Monitor.</p></html>"
  );
  configServer.send(200, "text/html; charset=utf-8", page);
}

void handleConfigurationSave() {
  if (!authenticateConfigRequest()) return;

  String nextSSID = configServer.arg("wifissid");
  String nextPassword = wifiPassword;
  String nextToken = configServer.arg("token").length() > 0 ? configServer.arg("token") : staticToken;
  String nextWsHost = configServer.arg("wshost");
  String portValue = configServer.arg("wsport");
  long nextWsPort = 0;
  bool validPort = portValue.length() > 0;
  for (size_t i = 0; i < portValue.length(); i++) {
    if (portValue[i] < '0' || portValue[i] > '9') {
      validPort = false;
      break;
    }
    nextWsPort = nextWsPort * 10 + (portValue[i] - '0');
    if (nextWsPort > 65535) {
      validPort = false;
      break;
    }
  }
  if (nextSSID.length() == 0 || nextSSID.length() > 32) {
    configServer.send(400, "text/plain; charset=utf-8", "SSID WiFi harus berisi 1-32 byte");
    return;
  }
  if (nextWsHost.length() == 0 || nextWsHost.length() > 253) {
    configServer.send(400, "text/plain; charset=utf-8", "Host WebSocket tidak valid");
    return;
  }
  if (!validPort || nextWsPort < 1 || nextWsPort > 65535) {
    configServer.send(400, "text/plain; charset=utf-8", "Port WebSocket harus 1-65535");
    return;
  }
  if (configServer.hasArg("clear_wifi_password")) {
    nextPassword = "";
  } else if (configServer.arg("wifipwd").length() > 0) {
    nextPassword = configServer.arg("wifipwd");
  }
  if (nextPassword.length() != 0 && (nextPassword.length() < 8 || nextPassword.length() > 63)) {
    configServer.send(400, "text/plain; charset=utf-8", "Password WiFi harus berisi 8-63 byte");
    return;
  }
  if (nextToken.length() == 0 || nextToken.length() > 768) {
    configServer.send(400, "text/plain; charset=utf-8", "Token device tidak valid");
    return;
  }

  String previousSSID = wifiSSID;
  String previousPassword = wifiPassword;
  String previousToken = staticToken;
  String previousWsHost = wsHost;
  uint16_t previousWsPort = wsPort;
  wifiSSID = nextSSID;
  wifiPassword = nextPassword;
  staticToken = nextToken;
  wsHost = nextWsHost;
  wsPort = static_cast<uint16_t>(nextWsPort);
  if (!saveConfig()) {
    wifiSSID = previousSSID;
    wifiPassword = previousPassword;
    staticToken = previousToken;
    wsHost = previousWsHost;
    wsPort = previousWsPort;
    configServer.send(500, "text/plain; charset=utf-8", "Gagal menyimpan konfigurasi ke LittleFS");
    return;
  }

  configServer.send(200, "text/html; charset=utf-8",
    "<!doctype html><html lang='id'><meta charset='utf-8'><h2>Konfigurasi tersimpan</h2>"
    "<p>Perangkat akan restart dalam 2 detik.</p></html>");
  restartPending = true;
  restartAt = millis() + 2000;
}

void startConfigurationServer() {
  if (configServerStarted) return;

  String chipId = String(ESP.getChipId(), HEX);
  while (chipId.length() < 6) chipId = "0" + chipId;
  accessPointPassword = "NT" + chipId;
  configServer.on("/", HTTP_GET, handleConfigurationPage);
  configServer.on("/generate_204", HTTP_GET, handleConfigurationPage);
  configServer.on("/hotspot-detect.html", HTTP_GET, handleConfigurationPage);
  configServer.on("/save", HTTP_POST, handleConfigurationSave);
  configServer.onNotFound([]() {
    configServer.sendHeader("Location", "/", true);
    configServer.send(302, "text/plain", "");
  });
  configServer.begin();
  configServerStarted = true;
  Serial.printf("[CONFIG] Web server port 80. Login admin / %s\n", accessPointPassword.c_str());
}

void startAccessPoint() {
  if (accessPointStarted) return;
  startConfigurationServer();
  WiFi.mode(WIFI_AP_STA);
  String chipId = String(ESP.getChipId(), HEX);
  while (chipId.length() < 4) chipId = "0" + chipId;
  String apSSID = "Poradaan-Dryer-" + chipId.substring(chipId.length() - 4);
  if (!WiFi.softAP(apSSID.c_str(), accessPointPassword.c_str())) {
    Serial.println("[AP] Gagal mengaktifkan access point konfigurasi");
    return;
  }
  accessPointStarted = true;
  Serial.printf("[AP] SSID: %s | Password: %s | Buka http://%s\n",
    apSSID.c_str(), accessPointPassword.c_str(), WiFi.softAPIP().toString().c_str());
}

void beginWebSocket() {
  if (webSocketStarted || WiFi.status() != WL_CONNECTED) return;
  String url = "/ws?token=" + staticToken;
  webSocket.begin(wsHost.c_str(), wsPort, url);
  webSocket.onEvent(webSocketEvent);
  webSocket.setReconnectInterval(5000);
  webSocketStarted = true;
  webSocketFallbackAt = millis() + 30000;
  Serial.printf("[WS] Menghubungkan ke %s:%u\n", wsHost.c_str(), wsPort);
}

void sendCommandResult(const char* command, bool success, const char* message) {
  if (!webSocket.isConnected()) {
    return;
  }

  StaticJsonDocument<256> result;
  result["type"] = "device_command_result";
  result["command"] = command;
  result["status"] = success ? "success" : "error";
  result["message"] = message;

  char jsonBuffer[256];
  if (serializeJson(result, jsonBuffer, sizeof(jsonBuffer)) == 0) {
    Serial.println("[WS] Gagal membuat hasil perintah");
    return;
  }
  webSocket.sendTXT(jsonBuffer);
}

void handleOtaUpdate(int targetVersion, const char* firmwareUrl) {
  if (targetVersion <= 0) {
    sendCommandResult("ota_update", false, "Versi firmware tujuan tidak valid");
    return;
  }
  if (!firmwareUrl || strlen(firmwareUrl) == 0) {
    sendCommandResult("ota_update", false, "URL firmware kosong");
    return;
  }
  if (strncmp(firmwareUrl, "https://", 8) != 0 && strncmp(firmwareUrl, "http://", 7) != 0) {
    sendCommandResult("ota_update", false, "URL firmware harus menggunakan HTTP atau HTTPS");
    return;
  }

  if (targetVersion == FIRMWARE_VERSION) {
    String message = "Versi firmware sudah sesuai (v" + String(FIRMWARE_VERSION) + ")";
    sendCommandResult("ota_update", true, message.c_str());
    return;
  }

  Serial.printf(
    "[OTA] Memulai update firmware v%d -> v%d dari %s\n",
    FIRMWARE_VERSION,
    targetVersion,
    firmwareUrl
  );
  ESPhttpUpdate.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  ESPhttpUpdate.rebootOnUpdate(true);

  t_httpUpdate_return result;
  if (strncmp(firmwareUrl, "https://", 8) == 0) {
    BearSSL::WiFiClientSecure secureClient;
    secureClient.setInsecure();
    result = ESPhttpUpdate.update(secureClient, firmwareUrl);
  } else {
    WiFiClient client;
    result = ESPhttpUpdate.update(client, firmwareUrl);
  }

  switch (result) {
    case HTTP_UPDATE_FAILED: {
      String message = "OTA gagal (" + String(ESPhttpUpdate.getLastError()) +
        "): " + ESPhttpUpdate.getLastErrorString();
      Serial.println("[OTA] " + message);
      sendCommandResult("ota_update", false, message.c_str());
      break;
    }
    case HTTP_UPDATE_NO_UPDATES:
      Serial.println("[OTA] Tidak ada pembaruan firmware");
      sendCommandResult("ota_update", false, "Tidak ada pembaruan firmware");
      break;
    case HTTP_UPDATE_OK:
      Serial.println("[OTA] Update berhasil; perangkat akan restart");
      break;
  }
}

void handleWebSocketText(uint8_t* payload, size_t length) {
  StaticJsonDocument<768> command;
  DeserializationError error = deserializeJson(command, payload, length);
  if (error) {
    Serial.printf("[WS] JSON perintah tidak valid: %s\n", error.c_str());
    return;
  }
  if (strcmp(command["type"] | "", "device_command") != 0) {
    return;
  }

  const char* commandName = command["command"] | "";
  if (strcmp(commandName, "ota_update") != 0) {
    return;
  }

  int targetVersion = command["firmware_version"] | 0;
  const char* firmwareUrl = command["firmware_url"] | "";
  handleOtaUpdate(targetVersion, firmwareUrl);
}

// ==========================================
// SETUP
// ==========================================
void setup() {
  pinMode(KELEMBAPAN, INPUT);
  pinMode(LED_BUILTIN, OUTPUT);
  Serial.begin(115200);
  delay(200);
  Serial.println("\n--- Memulai Inisialisasi ESP8266 Conveyor ---");

  if (!loadConfig()) {
    Serial.println("[CONFIG] Memakai konfigurasi bawaan; penyimpanan LittleFS mungkin tidak tersedia");
  }
  bool wifiConnected = connectToWiFi();
  startConfigurationServer();
  if (wifiConnected) {
    beginWebSocket();
  } else {
    startAccessPoint();
  }
}

// ==========================================
// CALLBACK EVENT WEBSOCKET
// ==========================================
void webSocketEvent(WStype_t type, uint8_t * payload, size_t length) {
  switch(type) {
    case WStype_DISCONNECTED:
      Serial.println("[WS] Terputus dari server!");
      if (webSocketFallbackAt == 0) webSocketFallbackAt = millis() + 30000;
      digitalWrite(LED_BUILTIN, LOW);
      break;

    case WStype_CONNECTED:
      Serial.printf("[WS] Terhubung ke server: %s\n", payload);
      webSocketFallbackAt = 0;
      digitalWrite(LED_BUILTIN, HIGH);
      // Kirim event awal saat terkoneksi
      {
        String readyPayload = String("{\"type\":\"device_ready\",\"device\":\"Dryer_ESP8266\",\"status\":\"online\",\"firmware_version\":") +
          String(FIRMWARE_VERSION) + "}";
        webSocket.sendTXT(readyPayload);
      }
      break;

    case WStype_TEXT:
      Serial.printf("[WS] Pesan diterima: %s\n", payload);
      handleWebSocketText(payload, length);
      break;

    case WStype_BIN:
      Serial.printf("[WS] Data biner diterima (%u bytes)\n", length);
      break;

    case WStype_ERROR:
      Serial.println("[WS] Error terjadi!");
      break;

    default:
      break;
  }
}

// ==========================================
// MAIN LOOP
// ==========================================
void loop() {
  if (configServerStarted) configServer.handleClient();
  if (restartPending && static_cast<int32_t>(millis() - restartAt) >= 0) {
    ESP.restart();
  }

  static bool wasConnected = true;
  static unsigned long lastReconnectAttempt = 0;
  static unsigned long wifiDisconnectedAt = 0;
  if (WiFi.status() != WL_CONNECTED) {
    if (wasConnected) {
      Serial.println("[WiFi] Koneksi terputus; mencoba menyambung kembali...");
      wasConnected = false;
      wifiDisconnectedAt = millis();
    }
    if (wifiDisconnectedAt > 0 && millis() - wifiDisconnectedAt >= 30000) {
      startAccessPoint();
    }
    if (millis() - lastReconnectAttempt >= 10000) {
      WiFi.disconnect(false);
      WiFi.begin(wifiSSID.c_str(), wifiPassword.c_str());
      lastReconnectAttempt = millis();
      Serial.printf("[WiFi] Mencoba kembali ke SSID: %s\n", wifiSSID.c_str());
    }
  } else {
    if (!wasConnected) {
      Serial.printf("[WiFi] Terhubung kembali! IP ESP: %s\n", WiFi.localIP().toString().c_str());
      wasConnected = true;
    }
    if (!webSocketStarted) beginWebSocket();
  }

  if (webSocketStarted) webSocket.loop();
  if (
    !webSocket.isConnected() &&
    webSocketFallbackAt != 0 &&
    static_cast<int32_t>(millis() - webSocketFallbackAt) >= 0
  ) {
    Serial.println("[WS] Belum terhubung setelah 30 detik; mengaktifkan AP konfigurasi.");
    webSocketFallbackAt = 0;
    startAccessPoint();
  }

  // Kirim data diagnostik & telemetri perangkat secara berkala ke server (setiap 5 detik)
  static unsigned long lastSent = 0;
  if (millis() - lastSent > 5000) {
    lastSent = millis();

    uint32_t chipId       = ESP.getChipId();
    float    freeHeapKb   = ESP.getFreeHeap() / 1024.0;
    uint8_t  heapFrag     = ESP.getHeapFragmentation();
    float    flashSizeKb  = ESP.getFlashChipSize() / 1024.0;
    float    freeSketchKb = ESP.getFreeSketchSpace() / 1024.0;
    int32_t  rssi         = WiFi.RSSI();
    String   resetRsn     = ESP.getResetReason();
    String   localIp      = WiFi.localIP().toString();
    String   macAddr      = WiFi.macAddress();
    String   ssid         = WiFi.SSID();
    String   bssid        = WiFi.BSSIDstr();
    int suhu = dht11.readTemperature();

    static int moistureSamples[5];
    static int moistureIndex = 0;
    static int moistureSum = 0;

    int rawKelembapan = analogRead(KELEMBAPAN);
    moistureSum -= moistureSamples[moistureIndex];
    moistureSamples[moistureIndex] = rawKelembapan;
    moistureSum += rawKelembapan;
    moistureIndex = (moistureIndex + 1) % 5;

    int filteredRawKelembapan = moistureSum / 5;
    int kelembapan = constrain(map(filteredRawKelembapan, MOISTURE_RAW_MIN, MOISTURE_RAW_MAX, 100, 0), 0, 100);

    // Cetak ke Serial Monitor
    Serial.printf("[TELEMETRY] ChipID: %08X | Free RAM: %.2f KB (%u%% frag) | Flash: %.2f KB | Free Sketch: %.2f KB | RSSI: %d dBm | IP: %s | MAC: %s | SSID: %s | BSSID: %s | Reset: %s | RH: %d%% (raw: %d)\n",
                  chipId, freeHeapKb, heapFrag, flashSizeKb, freeSketchKb, rssi, localIp.c_str(), macAddr.c_str(), ssid.c_str(), bssid.c_str(), resetRsn.c_str(), kelembapan, filteredRawKelembapan);

    // Kirim data ke WebSocket server dalam format JSON
    if (webSocket.isConnected()) {
      StaticJsonDocument<512> telemetry;
      telemetry["type"] = "device_telemetry";
      telemetry["chip_id"] = chipId;
      telemetry["free_heap_kb"] = freeHeapKb;
      telemetry["heap_fragmentation"] = heapFrag;
      telemetry["flash_chip_size_kb"] = flashSizeKb;
      telemetry["free_sketch_space_kb"] = freeSketchKb;
      telemetry["local_ip"] = localIp;
      telemetry["mac_address"] = macAddr;
      telemetry["ssid"] = ssid;
      telemetry["bssid"] = bssid;
      telemetry["rssi"] = rssi;
      telemetry["reset_reason"] = resetRsn;
      telemetry["suhu"] = suhu;
      telemetry["dht11"] = suhu;
      telemetry["kelembapan_raw"] = filteredRawKelembapan;
      telemetry["kelembapan"] = kelembapan;
      telemetry["firmware_version"] = FIRMWARE_VERSION;
      telemetry["uptime"] = millis() / 1000;

      char jsonBuffer[512];
      serializeJson(telemetry, jsonBuffer, sizeof(jsonBuffer));
      webSocket.sendTXT(jsonBuffer);
    }
  }
}
