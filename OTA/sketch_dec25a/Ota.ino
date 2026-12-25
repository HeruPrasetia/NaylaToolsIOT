#include <ESP8266WiFi.h>
#include <ArduinoOTA.h>

const char* ssid = "Anerira";
const char* password = "naylatools.com";

// Ganti true jika sedang mode oprek/menunggu upload OTA lewat Wi-Fi
// Ganti false jika sudah masuk mode hemat baterai (deep sleep aktif)
bool modeOTA = true; 

void setup() {
  Serial.begin(115200);
  
  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid, password);

  unsigned long startAttempt = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - startAttempt < 10000) {
    delay(200);
  }

  if (WiFi.status() == WL_CONNECTED) {
    // Konfigurasi nama perangkat di jaringan
    ArduinoOTA.setHostname("pricetag-01");
    // Opsional: kasih password OTA biar aman dari orang iseng
    ArduinoOTA.setPassword("admin123");

    ArduinoOTA.begin();

    if (modeOTA) {
      // Tahan 2 menit untuk kasih waktu kamu klik Upload di IDE
      unsigned long otaWindow = millis();
      while (millis() - otaWindow < 120000) {
        ArduinoOTA.handle();
        yield();
      }
    }
  }

  // --- DI SINI KODE AMBIL HARGA API & UPDATE OLED ---
  // ...

  // Masuk deep sleep 3 jam (3 * 3600 detik * 1.000.000 mikrodetik)
  // Pastikan GPIO16 tersambung ke RST!
  ESP.deepSleep(3ULL * 3600ULL * 1000000ULL); 
}

void loop() {
  // Kosong karena alur eksekusi selalu dari setup() lalu deepSleep
}