#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <OneWire.h>
#include <DallasTemperature.h>
#include <Servo.h>
#include <RTClib.h>
#include <SoftwareSerial.h>

LiquidCrystal_I2C lcd(0x27, 16, 2);

#define ONE_WIRE_BUS 4
const int turbidityPin = A1;
const int phPin = A0;
const int servoPin = 9;
const int relayPompa1 = 7;
const int relayPompa2 = 8;

OneWire oneWire(ONE_WIRE_BUS);
DallasTemperature tempSensor(&oneWire);
Servo servoMotor;
RTC_DS3231 rtc;
SoftwareSerial espSerial(2, 3); // RX, TX

// Waktu pakan (jam, menit)
int waktuPakan1[] = {8, 31};
int waktuPakan2[] = {12, 0};
int waktuPakan3[] = {17, 0};

unsigned long lastSlideTime = 0;
unsigned long lastSendTime = 0;
const unsigned long intervalSend = 1000;
unsigned long waktuMulaiPompa = 0;
const unsigned long durasiPompa = 120000;
int slideIndex = 0;

bool sudahPakan = false;
bool pompaAktif = false;

void setup() {
  Serial.begin(9600);
  espSerial.begin(9600);
  lcd.begin(16, 2);
  lcd.backlight();
  tempSensor.begin();

  pinMode(relayPompa1, OUTPUT);
  pinMode(relayPompa2, OUTPUT);
  digitalWrite(relayPompa1, HIGH);
  digitalWrite(relayPompa2, HIGH);

  if (!rtc.begin()) {
    Serial.println("RTC tidak ditemukan!");
    while (1);
  }

  if (rtc.lostPower()) {
    rtc.adjust(DateTime(F(__DATE__), F(__TIME__)));
  }
}

void loop() {
  DateTime now = rtc.now();
  float suhu = getTemperature();
  float ntu = readTurbidity();
  float ph = readPH();
  float fuzzyScore = getFuzzyScore(ntu, ph, suhu);
  String kategori = fuzzyScore >= 0.7 ? "Ideal" : "Buruk";

  Serial.print("Waktu: ");
  Serial.print(now.hour());
  Serial.print(":");
  Serial.print(now.minute());
  Serial.print(" | Suhu: ");
  Serial.print(suhu);
  Serial.print("°C | pH: ");
  Serial.print(ph);
  Serial.print(" | NTU: ");
  Serial.print(ntu);
  Serial.print(" => ");
  Serial.print(kategori);
  Serial.print(" | Fuzzy: ");
  Serial.println(fuzzyScore, 2);

  // Tampilan LCD bergantian
  if (millis() - lastSlideTime > 3000) {
    lastSlideTime = millis();
    slideIndex = (slideIndex + 1) % 2;
    lcd.clear();

    if (slideIndex == 0) {
      lcd.setCursor(0, 0);
      lcd.print("pH:");
      lcd.print(ph, 1);
      lcd.print(" N:");
      lcd.print(ntu, 0);
      lcd.setCursor(0, 1);
      lcd.print("T:");
      lcd.print(suhu, 1);
      lcd.print(" ");
      lcd.print(kategori == "Ideal" ? "I" : "B");
      lcd.print(" F:");
      lcd.print(fuzzyScore, 1);
    } else if (slideIndex == 1 && sudahPakan) {
      lcd.setCursor(0, 0);
      lcd.print("  PAKAN DIBERIKAN ");
      lcd.setCursor(0, 1);
      lcd.print("Jam ");
      lcd.print(now.hour());
      lcd.print(":");
      lcd.print(now.minute() < 10 ? "0" : "");
      lcd.print(now.minute());
    }
  }

  bool waktuPakan = (
    (now.hour() == waktuPakan1[0] && now.minute() == waktuPakan1[1]) ||
    (now.hour() == waktuPakan2[0] && now.minute() == waktuPakan2[1]) ||
    (now.hour() == waktuPakan3[0] && now.minute() == waktuPakan3[1])
  );

  if (waktuPakan && !sudahPakan) {
    Serial.println(">> WAKTU PAKAN TIBA!");

    if (kategori == "Ideal") {
      Serial.println(">> Memberi pakan (servo aktif)");
      servoMotor.attach(servoPin);
      servoMotor.write(90);
      delay(1000);
      servoMotor.write(0);
      delay(500);
      servoMotor.detach();
    } else {
      Serial.println(">> Kondisi buruk, pompa aktif 2 menit");
      digitalWrite(relayPompa1, LOW);
      digitalWrite(relayPompa2, LOW);
      pompaAktif = true;
      waktuMulaiPompa = millis();
      Serial.println(String(suhu, 1) + "|" + String(ph, 1) + "|" + String(ntu, 0) + "|" + String(fuzzyScore, 2) + "|AUTO_ON");
    }

    sudahPakan = true;
  }

  if (!waktuPakan) sudahPakan = false;

  if (pompaAktif && (millis() - waktuMulaiPompa >= durasiPompa)) {
    Serial.println(">> 2 menit selesai, pompa dimatikan");
    digitalWrite(relayPompa1, HIGH);
    digitalWrite(relayPompa2, HIGH);
    pompaAktif = false;
    Serial.println(String(suhu, 1) + "|" + String(ph, 1) + "|" + String(ntu, 0) + "|" + String(fuzzyScore, 2) + "|AUTO_OFF");
  }

  // ✅ Kirim data ke ESP
  if (millis() - lastSendTime >= intervalSend) {
    lastSendTime = millis();

    String waktuRTC = String(now.year()) + "-" + String(now.month()) + "-" + String(now.day()) + " " +
                      String(now.hour()) + ":" + String(now.minute()) + ":" + String(now.second());

    // int statusAir = (kategori == "Ideal") ? 1 : 0;
    // String dataKirim = String(suhu, 2) + "|" + String(ph, 2) + "|" + String(ntu, 1) + "|" + String(fuzzyScore, 2);
    // String dataKirimLengkap = dataKirim + "|" + waktuRTC + "|" + String(statusAir);

    String kondisiAirStr = (kategori == "Ideal") ? "Ideal" : "Tidak Ideal";
    String dataKirim = String(suhu, 2) + "|" + String(ph, 2) + "|" + String(ntu, 1) + "|" + String(fuzzyScore, 2);
    String dataKirimLengkap = dataKirim + "|" + waktuRTC + "|" + kondisiAirStr;

    espSerial.println(dataKirimLengkap);
    Serial.println(">> Dikirim ke ESP: " + dataKirimLengkap);
  }

  // Terima perintah dari ESP8266
  if (espSerial.available()) {
    String perintah = espSerial.readStringUntil('\n');
    perintah.trim();
    Serial.println("Perintah dari ESP: " + perintah);
    if (perintah == "POMPA_ON") {
      digitalWrite(relayPompa1, LOW);
      digitalWrite(relayPompa2, LOW);
      pompaAktif = true;
      waktuMulaiPompa = millis();
      Serial.println("Pompa dinyalakan via perintah ESP");
    } else if (perintah == "POMPA_OFF") {
      digitalWrite(relayPompa1, HIGH);
      digitalWrite(relayPompa2, HIGH);
      pompaAktif = false;
      Serial.println("Pompa dimatikan via perintah ESP");
    }
  }

  delay(1000);
}

// ======================= Sensor & Fuzzy ========================
// float getTemperature() {
//   tempSensor.requestTemperatures();
//   return tempSensor.getTempCByIndex(0);
// }

float getTemperature() {
  tempSensor.requestTemperatures();
  delay(200); // jeda agar noise dari pembacaan suhu mereda
  return tempSensor.getTempCByIndex(0);
}


float readTurbidity() {
  int total = 0;
  for (int i = 0; i < 3; i++) {
    total += analogRead(turbidityPin);
    delay(50);  // jeda antar pembacaan agar tidak terlalu cepat
  }

  float raw = total / 3.0;

  // Kalibrasi:
  // Jernih (NTU 0)        = 628.90
  // Keruh sedang (17.5)   = 610.30
  // Sangat keruh (NTU 35) = 558.67

  float ntu = (628.90 - raw) * (35.0 / (628.90 - 558.67));
  return constrain(ntu, 0, 35);  // Batasi NTU ke rentang 0–35
}


float readPH() {
  delay(200); // beri jeda sebelum baca pH setelah sensor lain aktif
  int total = 0;
  for (int i = 0; i < 10; i++) { // ambil sampel lebih banyak biar stabil
    total += analogRead(phPin);
    delay(10);
  }
  int raw = total / 10;
  float voltage = (raw / 1023.0) * 5.0;
  float phValue = 7 - ((voltage - 3.4) / 0.18);
  return constrain(phValue, 0, 14);
}
// float readPH() {
//   int raw = analogRead(phPin);
//   float voltage = (raw / 1023.0) * 5.0;
//   float phValue = 7 - ((voltage - 3.4) / 0.18);
//   return constrain(phValue, 0, 14);
// }

float fuzzyNTU(float ntu) {
  if (ntu <= 10.0) return 1.0;
  else if (ntu <= 25.0) return (25.0 - ntu) / 15.0;
  else return 0.0;
}

float fuzzyPH(float ph) {
  if (ph >= 6.5 && ph <= 9.0) return 1.0;
  else if (ph < 6.5 && ph >= 5.0) return (ph - 5.0) / 1.5;         // Naik dari 0 ke 1
  else if (ph > 9.0 && ph <= 10.5) return (10.5 - ph) / 1.5;       // Turun dari 1 ke 0
  else return 0.0;
}

// float fuzzyPH(float ph) {
//   if (ph >= 6.0 && ph <= 8.5) return 1.0;
//   else if (ph < 6.0 && ph >= 4.5) return (ph - 4.5) / 1.5;
//   else if (ph > 8.5 && ph <= 10.0) return (10.0 - ph) / 1.5;
//   else return 0.0;
// }

float fuzzyTemp(float suhu) {
  if (suhu >= 25 && suhu <= 32) return 1.0;
  else if (suhu >= 21 && suhu < 25) return (suhu - 21) / 4.0;        // Naik dari 0 ke 1
  else if (suhu > 32 && suhu <= 36) return (36 - suhu) / 4.0;        // Turun dari 1 ke 0
  else return 0.0;
}

// float fuzzyTemp(float suhu) {
//   if (suhu >= 24 && suhu <= 32) return 1.0;
//   else if (suhu >= 20 && suhu < 24) return (suhu - 20) / 4.0;
//   else if (suhu > 32 && suhu <= 36) return (36 - suhu) / 4.0;
//   else return 0.0;
// }

float getFuzzyScore(float ntu, float ph, float suhu) {
  float ntuScore = fuzzyNTU(ntu);
  float phScore = fuzzyPH(ph);
  float suhuScore = fuzzyTemp(suhu);
  return (ntuScore + phScore + suhuScore) / 3.0;
}



