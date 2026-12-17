#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <ESP8266HTTPClient.h>
#include <ESP8266httpUpdate.h>
#include <WiFiClientSecureBearSSL.h>
#include <WebSocketsClient.h>
#include <ArduinoJson.h>
#include <SoftwareSerial.h>
#include <Adafruit_Fingerprint.h>
#include <LittleFS.h>

#define FIRMWARE_VERSION 5

// ---------------------------------------------------------
// Konfigurasi Pin Wemos D1 Mini (ESP8266)
// R558S: Kuning (TX) -> D5 (GPIO14), Hitam (RX) -> D6 (GPIO12)
// OLED I2C: SDA -> D2 (GPIO4), SCL -> D1 (GPIO5)
// ---------------------------------------------------------
#define R558_RX_PIN 14 // D5
#define R558_TX_PIN 12 // D6
#define OLED_SDA_PIN 4  // D2
#define OLED_SCL_PIN 5  // D1
#define OLED_I2C_ADDRESS 0x3C
#define OLED_RESET_PIN -1
#define CONFIG_FILE "/database.json"

Adafruit_SSD1306 oled(128, 64, &Wire, OLED_RESET_PIN);
bool oledReady = false;
SoftwareSerial mySerial(R558_RX_PIN, R558_TX_PIN);
Adafruit_Fingerprint finger = Adafruit_Fingerprint(&mySerial);
WebSocketsClient webSocket;

const char* defaultWsHost = "192.168.1.19";
const int defaultWsPort = 3003;

// Ubah token ini sesuai token device yang terdaftar di menu Master Device.
const char* defaultStaticToken = "eyJhbGciOiJIUzI1NiIsInR5cCI6IkpXVCJ9.eyJ1c2VyX2lkIjoxLCJkZXZpY2VfaWQiOjIsInVzZXJfbmFtZSI6IkFCU0VOU0kiLCJsb2thc2lfaWQiOjEsInBlcnVzYWhhYW5faWQiOiIxIiwibmFtYV9wZXJ1c2FoYWFuIjoiTmF5bGFUb29scyIsImVtYWlsIjoiaGVydS5wcmFzZXRpQGdtYWlsLmNvbSIsIm5hbWFfZGF0YWJhc2UiOiJlbmNfTktITGxxc2VmOGlXMnhlanNiQ3BfU3VuT2ZrNVJ3UGx1eFQ2RGtnV1RQWi1fMUFVOUVJM2dUMkQiLCJpYXQiOjE3OTU5MzgxOTR9.xusVUEpi38nSyIXIb0ITsfuemgYxpjhYuPz-M7ekkVE";

StaticJsonDocument<1024> config;
String wifiSSID = "Anerira";
String wifiPassword = "naylatools.com";
String staticToken = defaultStaticToken;
String wsHost = defaultWsHost;
uint16_t wsPort = defaultWsPort;
ESP8266WebServer configServer(80);
bool configStorageReady = false;
bool restartPending = false;
unsigned long restartAt = 0;
bool configServerStarted = false;
bool accessPointStarted = false;
bool webSocketStarted = false;
unsigned long webSocketFallbackAt = 0;
String accessPointPassword;

// ---------------------------------------------------------
// Helper tampilan OLED 128x64
// ---------------------------------------------------------
void oledPrintLine(uint8_t row, const String& text) {
  if (!oledReady) return;

  String line = text;
  const uint8_t maxCharacters = 21;
  if (line.length() > maxCharacters) {
    line = line.substring(0, maxCharacters);
  }

  int16_t x1;
  int16_t y1;
  uint16_t textWidth;
  uint16_t textHeight;
  oled.getTextBounds(line, 0, 0, &x1, &y1, &textWidth, &textHeight);
  int16_t x = (oled.width() - textWidth) / 2;
  oled.setCursor(x, row == 0 ? 18 : 42);
  oled.print(line);
}

void lcdShowStatus(const String& line0, const String& line1) {
  if (!oledReady) return;

  oled.clearDisplay();
  oled.setTextSize(1);
  oled.setTextColor(SSD1306_WHITE);
  oled.setTextWrap(false);

  bool wifiConnected = WiFi.status() == WL_CONNECTED;
  bool serverConnected = webSocket.isConnected();

  oled.drawCircle(4, 4, 3, SSD1306_WHITE);
  if (wifiConnected) oled.fillCircle(4, 4, 1, SSD1306_WHITE);
  oled.setCursor(11, 0);
  oled.print(wifiConnected ? "WiFi:ON" : "WiFi:OFF");

  oled.drawCircle(72, 4, 3, SSD1306_WHITE);
  if (serverConnected) oled.fillCircle(72, 4, 1, SSD1306_WHITE);
  oled.setCursor(79, 0);
  oled.print(serverConnected ? "WS:ON" : "WS:OFF");

  oled.drawLine(0, 11, oled.width() - 1, 11, SSD1306_WHITE);
  oledPrintLine(0, line0);
  oledPrintLine(1, line1);
  oled.display();
}

void lcdShowStandby() {
  if (accessPointStarted) {
    lcdShowStatus("Mode Konfigurasi", WiFi.softAPIP().toString());
    finger.LEDcontrol(FINGERPRINT_LED_OFF, 0, FINGERPRINT_LED_BLUE, 0);
    return;
  }

  String statusWs = webSocket.isConnected() ? "ONLINE" : "OFFLINE";
  lcdShowStatus("ABSENSI V" + String(FIRMWARE_VERSION), "Tempel Jari...");
  finger.LEDcontrol(FINGERPRINT_LED_OFF, 0, FINGERPRINT_LED_BLUE, 0);
}

void tampilkanMenu();
int bacaNomorID();
void prosesDaftarJari(int id, bool fromWs);
void menuDaftarJari();
void menuBacaJari();
void menuHapusJari();
void menuFormatDatabase();
void webSocketEvent(WStype_t type, uint8_t* payload, size_t length);
void handleWebSocketText(uint8_t* payload, size_t length);
void beginWebSocket();
void startAccessPoint();
void handleConfigurationPage();
void handleConfigurationSave();

void setDefaultConfig() {
  config.clear();
  config["token"] = defaultStaticToken;
  config["wifissid"] = "Anerira";
  config["wifipwd"] = "naylatools.com";
  config["wshost"] = defaultWsHost;
  config["wsport"] = defaultWsPort;
}

bool saveConfig() {
  if (!configStorageReady) {
    return false;
  }

  config["token"] = staticToken;
  config["wifissid"] = wifiSSID;
  config["wifipwd"] = wifiPassword;
  config["wshost"] = wsHost;
  config["wsport"] = wsPort;

  File configFile = LittleFS.open(CONFIG_FILE, "w");
  if (!configFile) {
    Serial.println("[FS] Gagal membuka file konfigurasi untuk ditulis");
    return false;
  }

  size_t bytesWritten = serializeJson(config, configFile);
  configFile.println();
  configFile.close();
  return bytesWritten > 0;
}

bool loadConfig() {
  if (!LittleFS.begin()) {
    Serial.println("[FS] Gagal mount LittleFS, mencoba format...");
    if (!LittleFS.format() || !LittleFS.begin()) {
      Serial.println("[FS] LittleFS tetap gagal dimount");
      configStorageReady = false;
      return false;
    }
  }
  configStorageReady = true;

  bool shouldSave = false;
  File configFile = LittleFS.open(CONFIG_FILE, "r");
  if (!configFile) {
    setDefaultConfig();
    shouldSave = true;
  } else {
    DeserializationError error = deserializeJson(config, configFile);
    configFile.close();
    if (error || !config.is<JsonObject>()) {
      Serial.printf("[FS] Konfigurasi tidak valid: %s\n", error.c_str());
      setDefaultConfig();
      shouldSave = true;
    }
  }

  if (!config["token"].is<const char*>()) {
    config["token"] = defaultStaticToken;
    shouldSave = true;
  }
  if (!config["wifissid"].is<const char*>()) {
    config["wifissid"] = "Anerira";
    shouldSave = true;
  }
  if (!config["wifipwd"].is<const char*>()) {
    config["wifipwd"] = "naylatools.com";
    shouldSave = true;
  }
  if (!config["wshost"].is<const char*>() || config["wshost"].as<String>().length() == 0) {
    config["wshost"] = defaultWsHost;
    shouldSave = true;
  }
  if (!config["wsport"].is<int>() || config["wsport"].as<int>() < 1 || config["wsport"].as<int>() > 65535) {
    config["wsport"] = defaultWsPort;
    shouldSave = true;
  }

  staticToken = config["token"].as<String>();
  wifiSSID = config["wifissid"].as<String>();
  wifiPassword = config["wifipwd"].as<String>();
  wsHost = config["wshost"].as<String>();
  wsPort = config["wsport"].as<uint16_t>();

  if (shouldSave) {
    saveConfig();
  }
  Serial.printf("[CONFIG] SSID: %s\n", wifiSSID.c_str());
  return true;
}

void scanAvailableWiFi() {
  Serial.println("\n[WiFi] Memindai jaringan yang tersedia...");
  int networkCount = WiFi.scanNetworks();
  if (networkCount < 0) {
    Serial.printf("[WiFi] Pemindaian gagal (kode=%d)\n", networkCount);
    WiFi.scanDelete();
    return;
  }
  if (networkCount == 0) {
    Serial.println("[WiFi] Tidak ada jaringan ditemukan.");
  }

  for (int i = 0; i < networkCount; i++) {
    String ssid = WiFi.SSID(i);
    Serial.printf(
      "%d) %s | RSSI: %d dBm | channel: %d | %s\n",
      i + 1,
      ssid.length() > 0 ? ssid.c_str() : "<SSID tersembunyi>",
      WiFi.RSSI(i),
      WiFi.channel(i),
      WiFi.encryptionType(i) == ENC_TYPE_NONE ? "terbuka" : "terproteksi"
    );
  }
  WiFi.scanDelete();
}

bool connectToWiFi() {
  lcdShowStatus("Menghubungkan...", wifiSSID);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.persistent(false);
  WiFi.begin(wifiSSID.c_str(), wifiPassword.c_str());
  Serial.printf("[WiFi] Menghubungkan ke %s", wifiSSID.c_str());

  unsigned long connectStartedAt = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - connectStartedAt < 30000) {
    delay(500);
    Serial.print(".");
    yield();
  }

  if (WiFi.status() != WL_CONNECTED) {
    Serial.printf("\n[WiFi] Gagal terhubung (status=%d).\n", WiFi.status());
    return false;
  }
  String ipStr = WiFi.localIP().toString();
  Serial.printf("\n[WiFi] Terhubung! IP ESP: %s\n", ipStr.c_str());
  lcdShowStatus("WiFi Terhubung!", ipStr);
  delay(1200);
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
  if (configServer.authenticate("admin", accessPointPassword.c_str())) {
    return true;
  }
  configServer.requestAuthentication(BASIC_AUTH, "Poradaan Fingerprint Config");
  return false;
}

void handleConfigurationPage() {
  if (!authenticateConfigRequest()) return;

  String page = F(
    "<!doctype html><html lang='id'><meta charset='utf-8'>"
    "<meta name='viewport' content='width=device-width,initial-scale=1'>"
    "<title>Konfigurasi Fingerprint</title>"
    "<style>body{font:16px sans-serif;max-width:560px;margin:32px auto;padding:0 16px}"
    "label{display:block;margin:16px 0 6px}input{box-sizing:border-box;width:100%;padding:10px}"
    "button{margin-top:20px;padding:12px;width:100%}.hint{color:#555;font-size:14px}</style>"
    "<h2>Konfigurasi Poradaan Fingerprint</h2>"
    "<p>Perubahan disimpan ke LittleFS dan perangkat akan restart.</p>"
    "<form method='post' action='/save'>"
    "<label>SSID WiFi</label><input name='wifissid' maxlength='32' required value='"
  );
  page += escapeHtml(wifiSSID);
  page += F(
    "'><label>Password WiFi</label><input type='password' name='wifipwd' maxlength='64' "
    "placeholder='Kosongkan jika tidak diubah'>"
    "<label><input type='checkbox' name='clear_wifi_password' value='yes' style='width:auto'>"
    " Hapus password (untuk WiFi terbuka)</label>"
    "<label>Host/IP WebSocket</label><input name='wshost' maxlength='253' required value='"
  );
  page += escapeHtml(wsHost);
  page += F(
    "'><label>Port WebSocket</label><input type='number' name='wsport' min='1' max='65535' required value='"
  );
  page += String(wsPort);
  page += F(
    "'><label>Token device</label><input type='password' name='token' "
    "placeholder='Kosongkan jika tidak diubah'>"
    "<button type='submit'>Simpan dan restart</button></form>"
    "<p class='hint'>WebSocket memakai path /ws?token=... . Login: admin / password AP "
    "(lihat Serial Monitor).</p></html>"
  );
  configServer.send(200, "text/html; charset=utf-8", page);
}

void handleConfigurationSave() {
  if (!authenticateConfigRequest()) return;

  String nextSSID = configServer.arg("wifissid");
  String nextPassword = wifiPassword;
  String nextToken = staticToken;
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
    configServer.send(400, "text/plain; charset=utf-8", "SSID WiFi tidak valid");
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
  if (configServer.arg("token").length() > 0) {
    nextToken = configServer.arg("token");
  }
  if (nextToken.length() == 0) {
    configServer.send(400, "text/plain; charset=utf-8", "Token device tidak boleh kosong");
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

  configServer.send(
    200,
    "text/html; charset=utf-8",
    "<!doctype html><html lang='id'><meta charset='utf-8'><h2>Konfigurasi tersimpan</h2>"
    "<p>Perangkat akan restart dalam 2 detik. Hubungkan kembali ke WiFi yang baru.</p></html>"
  );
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
  Serial.printf("[CONFIG] Web server aktif di port 80. Login admin / %s\n", accessPointPassword.c_str());
}

void startAccessPoint() {
  if (accessPointStarted) return;
  startConfigurationServer();
  WiFi.mode(WIFI_AP_STA);

  String chipId = String(ESP.getChipId(), HEX);
  while (chipId.length() < 4) chipId = "0" + chipId;
  String apSSID = "Poradaan-Finger-" + chipId.substring(chipId.length() - 4);
  if (!WiFi.softAP(apSSID.c_str(), accessPointPassword.c_str())) {
    Serial.println("[AP] Gagal mengaktifkan access point konfigurasi");
    return;
  }

  accessPointStarted = true;
  String ipStr = WiFi.softAPIP().toString();
  Serial.printf("[AP] SSID: %s | Password: %s | Buka http://%s\n", apSSID.c_str(), accessPointPassword.c_str(), ipStr.c_str());
  lcdShowStatus("Mode Konfigurasi", ipStr);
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

void sendWsLog(const char* level, const char* message) {
  if (!webSocket.isConnected()) return;

  StaticJsonDocument<256> doc;
  doc["type"] = "device_log";
  doc["level"] = level;
  doc["message"] = message;

  char jsonBuffer[256];
  if (serializeJson(doc, jsonBuffer, sizeof(jsonBuffer)) > 0) {
    webSocket.sendTXT(jsonBuffer);
  }
}

void sendCommandResult(
  const char* command,
  bool success,
  const char* message,
  int fingerId = 0,
  int deletedCount = -1,
  int failedCount = -1
) {
  if (!webSocket.isConnected()) return;

  StaticJsonDocument<256> result;
  result["type"] = "device_command_result";
  result["command"] = command;
  result["status"] = success ? "success" : "error";
  result["message"] = message;
  if (fingerId > 0) {
    result["finger_id"] = fingerId;
  }
  if (deletedCount >= 0) {
    result["deleted_count"] = deletedCount;
  }
  if (failedCount >= 0) {
    result["failed_count"] = failedCount;
  }

  char jsonBuffer[256];
  if (serializeJson(result, jsonBuffer, sizeof(jsonBuffer)) > 0) {
    webSocket.sendTXT(jsonBuffer);
  }
}

int findAvailableFingerId() {
  for (int slot = 1; slot <= 63; slot++) {
    if (finger.loadModel(slot) != FINGERPRINT_OK) {
      return slot;
    }
    yield();
  }
  return 0;
}

const char* updateDeviceSettings(JsonVariantConst rawSettings) {
  if (!rawSettings.is<JsonObjectConst>() || !rawSettings.as<JsonObjectConst>().containsKey("token")) {
    return "Token wajib disertakan";
  }

  JsonObjectConst settings = rawSettings.as<JsonObjectConst>();
  String nextSSID = wifiSSID;
  String nextPassword = wifiPassword;
  String nextToken = staticToken;
  String nextWsHost = wsHost;
  uint16_t nextWsPort = wsPort;

  if (settings.containsKey("wifissid")) {
    if (!settings["wifissid"].is<const char*>()) return "SSID WiFi tidak valid";
    const char* value = settings["wifissid"].as<const char*>();
    if (strlen(value) == 0) return "SSID WiFi tidak valid";
    nextSSID = value;
  }
  if (settings.containsKey("wifipwd")) {
    if (!settings["wifipwd"].is<const char*>()) return "Password WiFi tidak valid";
    nextPassword = settings["wifipwd"].as<const char*>();
  }
  if (!settings["token"].is<const char*>() || strlen(settings["token"]) == 0) {
    return "Token device tidak valid";
  }
  nextToken = settings["token"].as<const char*>();
  if (settings.containsKey("wshost")) {
    if (!settings["wshost"].is<const char*>() || strlen(settings["wshost"]) == 0) {
      return "Host WebSocket tidak valid";
    }
    nextWsHost = settings["wshost"].as<const char*>();
  }
  if (settings.containsKey("wsport")) {
    if (!settings["wsport"].is<int>()) return "Port WebSocket tidak valid";
    int value = settings["wsport"].as<int>();
    if (value < 1 || value > 65535) return "Port WebSocket harus 1-65535";
    nextWsPort = static_cast<uint16_t>(value);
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
  wsPort = nextWsPort;

  if (!saveConfig()) {
    wifiSSID = previousSSID;
    wifiPassword = previousPassword;
    staticToken = previousToken;
    wsHost = previousWsHost;
    wsPort = previousWsPort;
    return "Gagal menyimpan konfigurasi ke LittleFS";
  }
  return nullptr;
}

void syncFingerDatabase(JsonVariantConst rawFingerIds) {
  if (!rawFingerIds.is<JsonArrayConst>()) {
    sendCommandResult("sync_finger", false, "Daftar Finger ID tidak valid");
    return;
  }

  JsonArrayConst fingerIds = rawFingerIds.as<JsonArrayConst>();
  if (fingerIds.size() > 63) {
    sendCommandResult("sync_finger", false, "Jumlah Finger ID tidak valid");
    return;
  }

  bool registeredSlots[64] = {};
  for (JsonVariantConst rawFingerId : fingerIds) {
    if (!rawFingerId.is<int>()) {
      sendCommandResult("sync_finger", false, "Daftar Finger ID tidak valid");
      return;
    }

    int fingerId = rawFingerId.as<int>();
    if (fingerId < 1 || fingerId > 63) {
      sendCommandResult("sync_finger", false, "Finger ID harus antara 1-63");
      return;
    }
    registeredSlots[fingerId] = true;
  }

  lcdShowStatus("Sinkronisasi...", "Memeriksa sidik jari");
  uint8_t deletedCount = 0;
  uint8_t failedCount = 0;
  for (int fingerId = 1; fingerId <= 63; fingerId++) {
    uint8_t status = finger.loadModel(fingerId);
    if (status == FINGERPRINT_NOTFOUND || status == FINGERPRINT_BADLOCATION) {
      yield();
      continue;
    }
    if (status != FINGERPRINT_OK) {
      failedCount++;
      yield();
      continue;
    }

    if (!registeredSlots[fingerId]) {
      if (finger.deleteModel(fingerId) == FINGERPRINT_OK) {
        deletedCount++;
      } else {
        failedCount++;
      }
    }
    yield();
  }

  String resultMessage;
  if (deletedCount == 0 && failedCount == 0) {
    resultMessage = "Data sidik jari sudah sinkron";
  } else {
    resultMessage = "Sinkron selesai. Hapus: " + String(deletedCount) +
      ", gagal: " + String(failedCount);
  }

  lcdShowStatus("Sync Selesai", "Hapus: " + String(deletedCount) +
    " Gagal: " + String(failedCount));
  sendCommandResult(
    "sync_finger",
    failedCount == 0,
    resultMessage.c_str(),
    0,
    deletedCount,
    failedCount
  );
  delay(1500);
  lcdShowStandby();
}

// ---------------------------------------------------------
// FUNGSI DAFTAR (RAW AUTO-ENROLL 0x31 - 4x TAP) + OLED
// ---------------------------------------------------------
void prosesDaftarJari(int id, bool fromWs) {
  if (id == 0 && fromWs) {
    sendWsLog("info", "Mencari slot ID sidik jari yang tersedia...");
    id = findAvailableFingerId();
    if (id == 0) {
      finger.LEDcontrol(FINGERPRINT_LED_FLASHING, 25, FINGERPRINT_LED_RED, 3);
      sendCommandResult("enroll", false, "Memori sidik jari penuh (maksimal 63)");
      lcdShowStatus("MEMORI PENUH!", "Maksimal 63 ID");
      delay(1500);
      lcdShowStandby();
      return;
    }
  }

  if (id <= 0 || id > 63) {
    finger.LEDcontrol(FINGERPRINT_LED_FLASHING, 25, FINGERPRINT_LED_RED, 3);
    if (fromWs) sendCommandResult("enroll", false, "ID tidak valid (1-63)");
    lcdShowStatus("ID Tidak Valid!", "Harus 1 - 63");
    delay(1500);
    lcdShowStandby();
    return;
  }

  Serial.print("\nMendaftarkan ID #"); Serial.println(id);
  finger.LEDcontrol(FINGERPRINT_LED_BREATHING, 100, FINGERPRINT_LED_PURPLE, 0);
  lcdShowStatus("DAFTAR ID #" + String(id), "Siapkan Jari...");

  while (mySerial.available()) mySerial.read();

  uint8_t id_h = (id >> 8) & 0xFF;
  uint8_t id_l = id & 0xFF;
  uint8_t times = 0x04;

  uint16_t sum = 0x01 + 0x00 + 0x08 + 0x31 + id_h + id_l + times + 0x00 + 0x00;
  uint8_t packet[] = {
    0xEF, 0x01, 0xFF, 0xFF, 0xFF, 0xFF, 0x01, 0x00, 0x08,
    0x31, id_h, id_l, times, 0x00, 0x00,
    (uint8_t)(sum >> 8), (uint8_t)(sum & 0xFF)
  };

  mySerial.write(packet, sizeof(packet));

  unsigned long startTime = millis();
  bool isFinished = false;
  uint8_t tapCount = 0;

  while (millis() - startTime < 40000 && !isFinished) {
    webSocket.loop();
    yield();
    if (mySerial.available()) {
      if (mySerial.read() == 0xEF) {
        delay(5);
        if (mySerial.read() == 0x01) {
          uint8_t buf[12];
          int bytesRead = mySerial.readBytes(buf, 12);
          if (bytesRead == 12) {
            uint8_t confCode = buf[7];
            uint8_t p1 = buf[8];

            if (p1 == 0x00) {
              if (confCode == 0x00) {
                Serial.println("-> Sensor siap. TEMPELKAN jari Anda (4x Tap)...");
                lcdShowStatus("DAFTAR ID #" + String(id), "Tempel Jari (1/4)");
                if (fromWs) sendWsLog("info", "Sensor siap. Tempelkan jari (4x Tap)...");
              } else {
                Serial.println("-> Gagal memulai prosedur.");
                finger.LEDcontrol(FINGERPRINT_LED_FLASHING, 25, FINGERPRINT_LED_RED, 3);
                lcdShowStatus("DAFTAR GAGAL!", "Error Mulai");
                if (fromWs) sendCommandResult("enroll", false, "Gagal memulai prosedur Auto-Enroll");
                isFinished = true;
              }
            }
            else if (p1 == 0x01 && confCode == 0x00) {
              tapCount++;
              Serial.println("-> Gambar direkam! ANGKAT jari Anda sebentar.");
              lcdShowStatus("Tap " + String(tapCount) + "/4 OK!", "Angkat Jari...");
              if (fromWs) sendWsLog("info", "Gambar direkam, angkat jari sebentar...");
            }
            else if (p1 == 0x03 && confCode == 0x00) {
              Serial.println("-> TEMPELKAN KEMBALI jari Anda...");
              lcdShowStatus("DAFTAR ID #" + String(id), "Tempel Lagi (" + String(tapCount + 1) + "/4)");
              if (fromWs) sendWsLog("info", "Tempelkan kembali jari Anda...");
            }
            else if (p1 == 0x06) {
              if (confCode == 0x00) {
                Serial.println("\n[SUKSES] Sidik jari disimpan di ID #" + String(id));
                finger.LEDcontrol(FINGERPRINT_LED_FLASHING, 25, FINGERPRINT_LED_BLUE, 3);
                lcdShowStatus("DAFTAR SUKSES!", "Tersimpan ID #" + String(id));
                if (fromWs) {
                  String msg = "Sidik jari berhasil disimpan pada ID #" + String(id);
                  sendCommandResult("enroll", true, msg.c_str(), id);
                }
              } else {
                Serial.printf("\n[GAGAL MENYIMPAN] Kode: 0x%X\n", confCode);
                finger.LEDcontrol(FINGERPRINT_LED_FLASHING, 25, FINGERPRINT_LED_RED, 3);
                lcdShowStatus("SIMPAN GAGAL!", "Kode: 0x" + String(confCode, HEX));
                if (fromWs) {
                  String msg = "Gagal menyimpan sidik jari, kode: 0x" + String(confCode, HEX);
                  sendCommandResult("enroll", false, msg.c_str());
                }
              }
              isFinished = true;
            }
            else if (confCode != 0x00 && p1 != 0x06) {
              if (confCode == 0x26) {
                Serial.println("\n[GAGAL] Tekan jari lebih jelas (Kode 0x26).");
                finger.LEDcontrol(FINGERPRINT_LED_FLASHING, 25, FINGERPRINT_LED_RED, 3);
                lcdShowStatus("DAFTAR GAGAL!", "Tekan Lebih Jelas");
                if (fromWs) sendCommandResult("enroll", false, "Tekanan jari kurang jelas (0x26)");
                isFinished = true;
              } else {
                Serial.printf("   (Info respons sensor: 0x%X)\n", confCode);
              }
            }
            startTime = millis();
          }
        }
      }
    }
  }

  if (!isFinished) {
    Serial.println("\n[TIMEOUT] Waktu habis. Pendaftaran dibatalkan.");
    finger.LEDcontrol(FINGERPRINT_LED_FLASHING, 25, FINGERPRINT_LED_RED, 3);
    lcdShowStatus("WAKTU HABIS!", "Daftar Batal");
    if (fromWs) sendCommandResult("enroll", false, "Timeout pendaftaran sidik jari");
  }

  delay(2000);
  lcdShowStandby();
}

void handleOtaUpdate(int targetVersion, const char* firmwareUrl) {
  if (!firmwareUrl || strlen(firmwareUrl) == 0) {
    sendCommandResult("ota_update", false, "URL firmware kosong");
    return;
  }

  if (targetVersion > 0 && FIRMWARE_VERSION == targetVersion) {
    String msg = "Versi firmware sudah sesuai dengan server (v" + String(FIRMWARE_VERSION) + ")";
    sendCommandResult("ota_update", true, msg.c_str());
    return;
  }

  Serial.printf("[OTA] Memulai update firmware v%d -> v%d dari %s\n", FIRMWARE_VERSION, targetVersion, firmwareUrl);
  lcdShowStatus("UPDATE OTA...", "v" + String(FIRMWARE_VERSION) + " -> v" + String(targetVersion));
  finger.LEDcontrol(FINGERPRINT_LED_BREATHING, 80, FINGERPRINT_LED_PURPLE, 0);
  sendWsLog("info", ("Memulai download firmware OTA v" + String(targetVersion) + "...").c_str());

  ESPhttpUpdate.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  ESPhttpUpdate.rebootOnUpdate(true);

  t_httpUpdate_return ret;
  if (strncmp(firmwareUrl, "https://", 8) == 0) {
    BearSSL::WiFiClientSecure secureClient;
    secureClient.setInsecure();
    ret = ESPhttpUpdate.update(secureClient, firmwareUrl);
  } else {
    WiFiClient client;
    ret = ESPhttpUpdate.update(client, firmwareUrl);
  }

  switch (ret) {
    case HTTP_UPDATE_FAILED: {
      String errMsg = "OTA gagal (" + String(ESPhttpUpdate.getLastError()) + "): " + ESPhttpUpdate.getLastErrorString();
      Serial.println("[OTA] " + errMsg);
      finger.LEDcontrol(FINGERPRINT_LED_FLASHING, 25, FINGERPRINT_LED_RED, 3);
      lcdShowStatus("OTA GAGAL!", "Cek Koneksi/URL");
      sendCommandResult("ota_update", false, errMsg.c_str());
      delay(2000);
      lcdShowStandby();
      break;
    }
    case HTTP_UPDATE_NO_UPDATES:
      Serial.println("[OTA] Tidak ada pembaruan.");
      sendCommandResult("ota_update", false, "Tidak ada pembaruan firmware");
      lcdShowStandby();
      break;
    case HTTP_UPDATE_OK:
      Serial.println("[OTA] Update berhasil, restarting...");
      break;
  }
}

void handleWebSocketText(uint8_t* payload, size_t length) {
  StaticJsonDocument<2048> command;
  DeserializationError error = deserializeJson(command, payload, length);
  if (error) return;

  const char* msgType = command["type"] | "";

  // Dukungan pesan balik dari server saat absensi diterima (opsional untuk tampil nama di OLED)
  if (strcmp(msgType, "attendance_ack") == 0) {
    const char* nama = command["nama"] | "Berhasil";
    const char* status = command["status"] | "ABSEN TERCATAT";
    String statusStr = String(status);
    if (statusStr.indexOf("GAGAL") >= 0 || statusStr.indexOf("TIDAK") >= 0 || statusStr.indexOf("ERROR") >= 0) {
      finger.LEDcontrol(FINGERPRINT_LED_FLASHING, 25, FINGERPRINT_LED_RED, 3);
    } else {
      finger.LEDcontrol(FINGERPRINT_LED_FLASHING, 25, FINGERPRINT_LED_BLUE, 2);
    }
    lcdShowStatus(status, nama);
    delay(2000);
    lcdShowStandby();
    return;
  }

  if (strcmp(msgType, "device_command") != 0) {
    return;
  }

  const char* commandName = command["command"] | "";
  if (strcmp(commandName, "update_settings") == 0) {
    const char* errorMessage = updateDeviceSettings(command["settings"]);
    if (errorMessage) {
      sendCommandResult(commandName, false, errorMessage);
      return;
    }
    lcdShowStatus("Setting Disimpan", "Restarting...");
    sendCommandResult(commandName, true, "Pengaturan tersimpan; device akan restart");
    restartPending = true;
    restartAt = millis() + 1000;
  } else if (strcmp(commandName, "enroll") == 0) {
    int id = command["finger_id"] | 0;
    prosesDaftarJari(id, true);
  } else if (strcmp(commandName, "delete") == 0) {
    int id = command["finger_id"] | 0;
    if (id > 0 && id <= 63 && finger.deleteModel(id) == FINGERPRINT_OK) {
      lcdShowStatus("HAPUS SUKSES", "ID #" + String(id) + " Dihapus");
      sendCommandResult(commandName, true, "Sidik jari berhasil dihapus");
    } else {
      lcdShowStatus("HAPUS GAGAL", "ID #" + String(id));
      sendCommandResult(commandName, false, "Gagal menghapus ID sidik jari");
    }
    delay(1500);
    lcdShowStandby();
  } else if (strcmp(commandName, "sync_finger") == 0) {
    syncFingerDatabase(command["finger_ids"]);
  } else if (strcmp(commandName, "format") == 0) {
    if (finger.emptyDatabase() == FINGERPRINT_OK) {
      lcdShowStatus("FORMAT SUKSES", "Memori Kosong");
      sendCommandResult(commandName, true, "Memori sensor berhasil diformat");
    } else {
      lcdShowStatus("FORMAT GAGAL", "Coba Lagi");
      sendCommandResult(commandName, false, "Gagal memformat memori sensor");
    }
    delay(1500);
    lcdShowStandby();
  } else if (strcmp(commandName, "ota_update") == 0) {
    int targetVersion = command["firmware_version"] | 0;
    const char* firmwareUrl = command["firmware_url"] | "";
    handleOtaUpdate(targetVersion, firmwareUrl);
  } else {
    sendCommandResult(commandName, false, "Perintah perangkat tidak dikenal");
  }
}

void webSocketEvent(WStype_t type, uint8_t* payload, size_t length) {
  switch (type) {
    case WStype_DISCONNECTED:
      Serial.println("[WS] Terputus dari server!");
      if (webSocketFallbackAt == 0) webSocketFallbackAt = millis() + 30000;
      lcdShowStandby();
      break;

    case WStype_CONNECTED: {
      Serial.printf("[WS] Terhubung ke server: %s\n", payload);
      webSocketFallbackAt = 0;
      String readyPayload = String("{\"type\":\"device_ready\",\"device\":\"Fingerprint_ESP8266\",\"status\":\"online\",\"firmware_version\":") + String(FIRMWARE_VERSION) + "}";
      webSocket.sendTXT(readyPayload);
      lcdShowStandby();
      break;
    }

    case WStype_TEXT:
      Serial.printf("[WS] Pesan diterima (%u bytes)\n", length);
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

void setup() {
  Serial.begin(115200);
  delay(200);

  // Inisialisasi OLED I2C pada D2 (SDA) dan D1 (SCL)
  Wire.begin(OLED_SDA_PIN, OLED_SCL_PIN);
  if (oled.begin(SSD1306_SWITCHCAPVCC, OLED_I2C_ADDRESS)) {
    oledReady = true;
    lcdShowStatus("Poradaan IoT", "Inisialisasi...");
  } else {
    Serial.println("[OLED] Gagal inisialisasi SSD1306 pada alamat I2C 0x3C");
  }

  Serial.println("\n\n=====================================");
  Serial.println("  SISTEM SIDIK JARI GROW R558        ");
  Serial.println("=====================================");

  // Inisialisasi Sensor R558S pada D5 (RX) dan D6 (TX)
  mySerial.begin(57600);
  delay(50);

  if (finger.verifyPassword()) {
    Serial.println("[V] Sensor R558 Terhubung!");
    lcdShowStatus("Sensor R558S OK", "Memuat Sistem...");
    delay(800);
  } else {
    Serial.println("[X] Sensor TIDAK DITEMUKAN. Cek kabel D5 & D6.");
    lcdShowStatus("SENSOR ERROR!", "Cek Kabel D5/D6");
    while (1) {
      delay(100);
      yield();
    }
  }

  finger.getTemplateCount();
  Serial.print("Jumlah sidik jari tersimpan: ");
  Serial.println(finger.templateCount);

  if (!loadConfig()) {
    Serial.println("[CONFIG] Menggunakan konfigurasi bawaan");
  }

  bool wifiConnected = connectToWiFi();
  startConfigurationServer();
  if (wifiConnected) {
    beginWebSocket();
  } else {
    startAccessPoint();
  }

  lcdShowStandby();
  tampilkanMenu();
}

void loop() {
  if (restartPending && static_cast<int32_t>(millis() - restartAt) >= 0) {
    ESP.restart();
  }

  if (configServerStarted) configServer.handleClient();

  static bool wasConnected = true;
  static unsigned long lastReconnectAttempt = 0;
  static unsigned long wifiDisconnectedAt = 0;
  static uint8_t failedReconnectAttempts = 0;

  if (WiFi.status() != WL_CONNECTED) {
    if (wasConnected) {
      Serial.println("[WiFi] Koneksi terputus; mencoba menyambung kembali...");
      lcdShowStatus("WiFi Terputus!", "Menyambung...");
      wasConnected = false;
      wifiDisconnectedAt = millis();
    }
    if (wifiDisconnectedAt > 0 && millis() - wifiDisconnectedAt >= 30000) {
      startAccessPoint();
    }
    if (millis() - lastReconnectAttempt >= 10000) {
      failedReconnectAttempts++;
      Serial.printf("[WiFi] Percobaan koneksi ulang ke-%u gagal.\n", failedReconnectAttempts);
      if (failedReconnectAttempts >= 3) {
        WiFi.disconnect(false);
        scanAvailableWiFi();
        Serial.printf("[WiFi] Mencoba kembali ke SSID: %s\n", wifiSSID.c_str());
        WiFi.begin(wifiSSID.c_str(), wifiPassword.c_str());
        failedReconnectAttempts = 0;
      } else {
        WiFi.reconnect();
      }
      lastReconnectAttempt = millis();
    }
    yield();
    return;
  }

  if (!wasConnected) {
    Serial.printf("[WiFi] Terhubung kembali! IP ESP: %s\n", WiFi.localIP().toString().c_str());
    wasConnected = true;
    failedReconnectAttempts = 0;
    lcdShowStandby();
  }

  if (!webSocketStarted) beginWebSocket();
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

  // Cek perintah dari Serial Monitor (opsional untuk maintenance via USB)
  if (Serial.available() > 0) {
    char pilihan = Serial.read();
    while (Serial.available() > 0) { Serial.read(); }

    switch (pilihan) {
      case '1':
        menuDaftarJari();
        tampilkanMenu();
        break;
      case '2':
        menuBacaJari();
        tampilkanMenu();
        break;
      case '3':
        menuHapusJari();
        tampilkanMenu();
        break;
      case '4':
        menuFormatDatabase();
        tampilkanMenu();
        break;
      default:
        break;
    }
  }

  // ---------------------------------------------------------
  // MODE STANDBY OTOMATIS: LANGSUNG BACA SIDIK JARI KAPAN SAJA
  // ---------------------------------------------------------
  uint8_t status = finger.getImage();
  if (status == FINGERPRINT_OK) {
    Serial.println("\n[!] Jari terdeteksi. Memproses...");
    finger.LEDcontrol(FINGERPRINT_LED_BREATHING, 100, FINGERPRINT_LED_PURPLE, 0);
    lcdShowStatus("Memproses...", "Tahan Sebentar");

    status = finger.image2Tz();
    if (status != FINGERPRINT_OK) {
      Serial.println(" -> Gambar kurang jelas. Coba lagi.");
      finger.LEDcontrol(FINGERPRINT_LED_FLASHING, 25, FINGERPRINT_LED_RED, 2);
      lcdShowStatus("Gambar Buram!", "Tempel Ulang");
      delay(1500);
      lcdShowStandby();
    } else {
      status = finger.fingerSearch();
      if (status == FINGERPRINT_OK) {
        Serial.println(" -> [AKSES DITERIMA] Sidik jari COCOK!");
        Serial.print("    - ID Pengguna : "); Serial.println(finger.fingerID);
        Serial.print("    - Akurasi     : "); Serial.println(finger.confidence);

        finger.LEDcontrol(FINGERPRINT_LED_FLASHING, 25, FINGERPRINT_LED_BLUE, 2);
        lcdShowStatus("AKSES DITERIMA!", "ID #" + String(finger.fingerID) + " (" + String(finger.confidence) + ")");

        if (webSocket.isConnected()) {
          StaticJsonDocument<256> attendance;
          attendance["type"] = "fingerprint_match";
          attendance["finger_id"] = finger.fingerID;
          attendance["confidence"] = finger.confidence;
          attendance["uptime"] = millis() / 1000;

          char jsonBuffer[256];
          if (serializeJson(attendance, jsonBuffer, sizeof(jsonBuffer)) > 0) {
            webSocket.sendTXT(jsonBuffer);
          }
        }
      } else {
        Serial.println(" -> [AKSES DITOLAK] Sidik jari tidak terdaftar.");
        finger.LEDcontrol(FINGERPRINT_LED_FLASHING, 25, FINGERPRINT_LED_RED, 3);
        lcdShowStatus("AKSES DITOLAK!", "Tidak Terdaftar");
      }
      delay(1800);
      lcdShowStandby();
    }
  }

  // ---------------------------------------------------------
  // TELEMETRI SETIAP 5 DETIK
  // ---------------------------------------------------------
  static unsigned long lastSent = 0;
  if (millis() - lastSent >= 5000) {
    lastSent = millis();

    finger.getTemplateCount();
    if (webSocket.isConnected()) {
      StaticJsonDocument<512> telemetry;
      telemetry["type"] = "device_telemetry";
      telemetry["chip_id"] = String(ESP.getChipId(), HEX);
      telemetry["free_heap_kb"] = ESP.getFreeHeap() / 1024.0;
      telemetry["heap_fragmentation"] = ESP.getHeapFragmentation();
      telemetry["flash_chip_size_kb"] = ESP.getFlashChipSize() / 1024.0;
      telemetry["free_sketch_space_kb"] = ESP.getFreeSketchSpace() / 1024.0;
      telemetry["local_ip"] = WiFi.localIP().toString();
      telemetry["mac_address"] = WiFi.macAddress();
      telemetry["ssid"] = WiFi.SSID();
      telemetry["bssid"] = WiFi.BSSIDstr();
      telemetry["rssi"] = WiFi.RSSI();
      telemetry["reset_reason"] = ESP.getResetReason();
      telemetry["template_count"] = finger.templateCount;
      telemetry["firmware_version"] = FIRMWARE_VERSION;
      telemetry["uptime"] = millis() / 1000;

      char jsonBuffer[512];
      if (serializeJson(telemetry, jsonBuffer, sizeof(jsonBuffer)) > 0) {
        webSocket.sendTXT(jsonBuffer);
      }
    }
  }

  delay(50);
}

void tampilkanMenu() {
  Serial.println("\n=====================================");
  Serial.println("Mode Standby Aktif. Menu Serial:");
  Serial.println("[1] DAFTAR (Mode Auto-Enroll 4x Tap)");
  Serial.println("[2] BACA / Identifikasi Manual");
  Serial.println("[3] HAPUS Sidik Jari Spesifik");
  Serial.println("[4] FORMAT / Kosongkan Seluruh Memori");
  Serial.println("=====================================\n");
}

int bacaNomorID() {
  int id = 0;
  while (true) {
    while (!Serial.available()) {
      webSocket.loop();
      delay(10);
    }
    id = Serial.parseInt();
    while (Serial.available() > 0) { Serial.read(); }

    if (id > 0 && id <= 63) {
      return id;
    } else {
      Serial.println("-> ID tidak valid! Masukkan angka 1 sampai 63:");
    }
  }
}

void menuDaftarJari() {
  Serial.println("\n--- MODE PENDAFTARAN OTOMATIS (AUTO-ENROLL) ---");
  Serial.println("Masukkan nomor ID (1-63):");
  lcdShowStatus("MENU DAFTAR", "Input ID di PC");
  int id = bacaNomorID();
  prosesDaftarJari(id, false);
}

void menuBacaJari() {
  Serial.println("\n--- MODE MEMBACA MANUAL ---");
  Serial.println("Ketik '0' dan Enter untuk KEMBALI ke Standby.");
  lcdShowStatus("MODE BACA", "Tempel Jari...");

  while (true) {
    webSocket.loop();
    yield();
    if (Serial.available() > 0) {
      if (Serial.read() == '0') {
        while (Serial.available() > 0) { Serial.read(); }
        Serial.println("Kembali ke Mode Standby...");
        lcdShowStandby();
        break;
      }
    }

    uint8_t status = finger.getImage();
    if (status == FINGERPRINT_OK) {
      status = finger.image2Tz();
      if (status != FINGERPRINT_OK) {
        Serial.println(" -> Gambar kurang jelas. Coba lagi.");
        lcdShowStatus("Gambar Buram!", "Tempel Ulang");
        delay(1500);
        lcdShowStatus("MODE BACA", "Tempel Jari...");
        continue;
      }
      status = finger.fingerSearch();
      if (status == FINGERPRINT_OK) {
        Serial.printf(" -> [COCOK] ID: %d | Akurasi: %d\n", finger.fingerID, finger.confidence);
        lcdShowStatus("COCOK! ID #" + String(finger.fingerID), "Skor: " + String(finger.confidence));
      } else {
        Serial.println(" -> [DITOLAK] Sidik jari tidak terdaftar.");
        lcdShowStatus("AKSES DITOLAK!", "Tidak Terdaftar");
      }
      delay(1500);
      lcdShowStatus("MODE BACA", "Tempel Jari...");
    }
    delay(50);
  }
}

void menuHapusJari() {
  Serial.println("\n--- MODE HAPUS ---");
  Serial.println("Masukkan nomor ID (1-63) yang ingin DIHAPUS:");
  lcdShowStatus("MENU HAPUS", "Input ID di PC");
  int id = bacaNomorID();
  if (finger.deleteModel(id) == FINGERPRINT_OK) {
    Serial.printf("[SUKSES] Sidik jari ID #%d telah dihapus.\n", id);
    lcdShowStatus("HAPUS SUKSES!", "ID #" + String(id) + " Dihapus");
  } else {
    Serial.println("[GAGAL] Tidak dapat menghapus ID tersebut.");
    lcdShowStatus("HAPUS GAGAL!", "ID #" + String(id));
  }
  delay(1500);
  lcdShowStandby();
}

void menuFormatDatabase() {
  Serial.println("\n--- MODE FORMAT DATABASE ---");
  Serial.println("Ketik 'Y' lalu Enter untuk lanjut, atau 'N' untuk batal.");
  lcdShowStatus("FORMAT MEMORI?", "Konfirmasi di PC");
  while (true) {
    webSocket.loop();
    yield();
    if (Serial.available() > 0) {
      char c = Serial.read();
      while (Serial.available() > 0) { Serial.read(); }

      if (c == 'Y' || c == 'y') {
        Serial.println("Memformat ulang memori Flash sensor...");
        lcdShowStatus("Memformat...", "Mohon Tunggu");
        uint8_t p = finger.emptyDatabase();
        if (p == FINGERPRINT_OK) {
          Serial.println("[SUKSES] Memori sensor telah direset total.");
          lcdShowStatus("FORMAT SUKSES!", "Memori Kosong");
        } else {
          Serial.println("[GAGAL] Gagal memformat memori.");
          lcdShowStatus("FORMAT GAGAL!", "Coba Lagi");
        }
        delay(1500);
        lcdShowStandby();
        break;
      } else if (c == 'N' || c == 'n') {
        Serial.println("Format dibatalkan.");
        lcdShowStandby();
        break;
      }
    }
  }
}