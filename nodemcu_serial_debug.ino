#include <ESP8266WiFi.h>
#include <FirebaseESP8266.h>
#include <SoftwareSerial.h>

// 🔧 Konfigurasi WiFi & Firebase
#define WIFI_SSID     "xiaomi"
#define WIFI_PASSWORD "12345678"
#define FIREBASE_HOST "channa-striata-watermonitoring-default-rtdb.firebaseio.com"
#define FIREBASE_AUTH "AIzaSyBtn-LTJc2z4yHZEhCVPPeQT90Asd1QLA0"

// Definisi kondisi
#define Ideal 1
#define Tidak_Ideal 0

// Serial ke Arduino (gunakan pin D5 & D6)
SoftwareSerial arduinoSerial(D5, D6);  // RX = D5, TX = D6

FirebaseData fbdo;
FirebaseAuth auth;
FirebaseConfig config;

unsigned long lastReconnectAttempt = 0;
unsigned long lastErrorLog = 0;

void setup() {
  Serial.begin(115200);
  arduinoSerial.begin(9600);

  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  Serial.print("🔌 Connecting to WiFi");
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\n✅ Connected to WiFi");

  config.host = FIREBASE_HOST;
  config.signer.tokens.legacy_token = FIREBASE_AUTH;

  Firebase.begin(&config, &auth);
  Firebase.reconnectWiFi(true);
  Serial.println("✅ Firebase initialized");
}

void loop() {
  if (!Firebase.ready()) {
    if (millis() - lastErrorLog > 10000) {
      Serial.println("⚠️ Firebase not ready.");
      lastErrorLog = millis();
    }
    reconnectIfNeeded();
    return;
  }

  if (arduinoSerial.available()) {
    String data = arduinoSerial.readStringUntil('\n');
    data.trim();
    Serial.println("📥 Data dari Arduino: " + data);

    float suhu, ph, ntu, fuzzy;
    String waktuRTC;
    int kondisi_air;

    if (parseSensorData(data, suhu, ph, ntu, fuzzy, waktuRTC, kondisi_air)) {
      // 🔧 Buat objek JSON
      FirebaseJson json;
      json.set("Suhu", suhu);
      json.set("pH", ph);
      json.set("Kekeruhan", ntu);
      json.set("Fuzzy", fuzzy);
      json.set("Waktu", waktuRTC);
      json.set("Kondisi_air", kondisi_air == Ideal ? "Ideal" : "Tidak Ideal");

      // 🔄 Kirim ke /sensor
      if (Firebase.set(fbdo, "/Sensor", json)) {
        Serial.println("✅ Data terkirim ke /Sensor");
      } else {
        Serial.println("❌ Gagal kirim ke /Sensor: " + fbdo.errorReason());
      }

      // 🕓 Buat key histori
      String waktuKey = waktuRTC;
      waktuKey.replace(" ", "_");
      waktuKey.replace(":", "-");
      waktuKey.replace(".", "-");

      // 🔄 Kirim ke /histori/<timestamp>
      if (Firebase.set(fbdo, "/Histori/" + waktuKey, json)) {
        Serial.println("✅ Histori tersimpan di /Histori/" + waktuKey);
      } else {
        Serial.println("❌ Gagal simpan histori: " + fbdo.errorReason());
      }

      // 🔁 Status pompa
      if (data.indexOf("AUTO_ON") >= 0) {
        Firebase.setString(fbdo, "/pompa/status", "ON");
      } else if (data.indexOf("AUTO_OFF") >= 0) {
        Firebase.setString(fbdo, "/pompa/status", "OFF");
      }

    } else {
      Serial.println("⚠️ Format data salah, parsing gagal.");
    }
  }

  delay(1500);  // Hindari spam Firebase
}

void reconnectIfNeeded() {
  if (millis() - lastReconnectAttempt > 30000) {
    Serial.println("🔁 Mencoba koneksi ulang ke Firebase...");
    Firebase.begin(&config, &auth);
    lastReconnectAttempt = millis();
  }
}

// 🧠 Parsing string dari Arduino
// Format: suhu|ph|ntu|fuzzy|waktu|kondisi_air[|AUTO_ON/OFF]
bool parseSensorData(const String &d, float &suhu, float &ph, float &ntu, float &fuzzy, String &waktuRTC, int &kondisi) {
  int p1 = d.indexOf('|');
  int p2 = d.indexOf('|', p1 + 1);
  int p3 = d.indexOf('|', p2 + 1);
  int p4 = d.indexOf('|', p3 + 1);
  int p5 = d.indexOf('|', p4 + 1);
  int p6 = d.indexOf('|', p5 + 1);  // posisi akhir kondisi_air

  if (p1 < 0 || p2 < 0 || p3 < 0 || p4 < 0 || p5 < 0) return false;

  suhu      = d.substring(0, p1).toFloat();
  ph        = d.substring(p1 + 1, p2).toFloat();
  ntu       = d.substring(p2 + 1, p3).toFloat();
  fuzzy     = d.substring(p3 + 1, p4).toFloat();
  waktuRTC  = d.substring(p4 + 1, p5);

  String kondisiStr = d.substring(p5 + 1, (p6 > 0 ? p6 : d.length()));
  kondisiStr.trim();

  if (kondisiStr == "Ideal") {
    kondisi = Ideal;
  } else if (kondisiStr == "Tidak Ideal") {
    kondisi = Tidak_Ideal;
  } else {
    Serial.println("⚠️ kondisi_air tidak valid: " + kondisiStr);
    return false;
  }

  return true;
}


