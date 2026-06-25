#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <WiFi.h>
#include <HTTPClient.h> 
#include <time.h> 

// --- KONFIGURASI FIREBASE & WIFI ---
String FIREBASE_HOST = "https://monitoring-banjir-rob-default-rtdb.asia-southeast1.firebasedatabase.app"; 
String FIREBASE_AUTH = "P2NZ5YvENja7GuZai1dJCAVj0J09g4vrNkOdB8F5";

#define WIFI_SSID "Wokwi-GUEST"
#define WIFI_PASSWORD ""

// --- DEKLARASI OBJEK & PIN ---
LiquidCrystal_I2C lcd(0x27, 16, 2); 

#define TRIG_PIN 5
#define ECHO_PIN 18
#define LED_HIJAU 27
#define LED_KUNING 14
#define LED_MERAH 12
#define BUZZER_PIN 13

// --- VARIABEL PEMBACAAN ---
float distance;
String statusPeringatan;
String statusTerakhir = "";
float jarakTerakhir = 0.0;

// Rate Limiting Firebase
unsigned long timerFirebase = 0; 
const int intervalFirebase = 5000; 

// Konfigurasi NTP
const char* ntpServer = "pool.ntp.org";
const long  gmtOffset_sec = 25200; 
const int   daylightOffset_sec = 0;

void setup() {
  Serial.begin(115200);
  
  lcd.init();
  lcd.backlight();
  pinMode(TRIG_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);
  pinMode(LED_HIJAU, OUTPUT);
  pinMode(LED_KUNING, OUTPUT);
  pinMode(LED_MERAH, OUTPUT);
  pinMode(BUZZER_PIN, OUTPUT);

  lcd.setCursor(0, 0);
  lcd.print("Connecting Wi-Fi");

  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
  }
  
  // VALIDASI NTP: Memastikan waktu benar-benar sinkron (Bukan tahun 1970)
  lcd.clear();
  lcd.print("Sync Waktu NTP..");
  configTime(gmtOffset_sec, daylightOffset_sec, ntpServer);
  
  struct tm timeinfo;
  while (!getLocalTime(&timeinfo)) {
    delay(500);
  }
  
  lcd.clear();
  lcd.print("System Ready!");
  delay(2000);
  lcd.clear();
}

// Fungsi khusus untuk membaca jarak satu kali
float bacaSensor() {
  digitalWrite(TRIG_PIN, LOW);
  delayMicroseconds(2);
  digitalWrite(TRIG_PIN, HIGH);
  delayMicroseconds(10);
  digitalWrite(TRIG_PIN, LOW);

  long duration = pulseIn(ECHO_PIN, HIGH, 30000); 
  if (duration == 0) return -1.0; // Tanda error
  return duration * 0.034 / 2;
}

void loop() {
  // 1. FILTERING SENSOR (Mengambil rata-rata dari 3x pembacaan)
  // Mencegah alarm palsu akibat cipratan air atau riak gelombang
  float totalJarak = 0;
  int bacaanValid = 0;

  for (int i = 0; i < 3; i++) {
    float bacaanTemp = bacaSensor();
    if (bacaanTemp > 0) {
      totalJarak += bacaanTemp;
      bacaanValid++;
    }
    delay(10); 
  }

  // Jika ada data yang valid, hitung rata-ratanya
  if (bacaanValid > 0) {
    distance = totalJarak / bacaanValid;
  } else {
    distance = jarakTerakhir; // Fail-safe jika sensor benar-benar nge-blank
  }

  // 2. Logika Peringatan Banjir Rob
  if (distance > 150) {
    statusPeringatan = "AMAN";
    updateIndikator(HIGH, LOW, LOW, LOW);
  } 
  else if (distance <= 150 && distance > 50) {
    statusPeringatan = "WASPADA";
    updateIndikator(LOW, HIGH, LOW, LOW);
  } 
  else if (distance <= 50) {
    statusPeringatan = "BAHAYA";
    updateIndikator(LOW, LOW, HIGH, HIGH);
  }

  // 3. Tampilkan di LCD
  lcd.setCursor(0, 0);
  lcd.print("Jarak: "); lcd.print(distance); lcd.print(" cm  ");
  lcd.setCursor(0, 1);
  lcd.print("Stts: "); lcd.print(statusPeringatan); lcd.print("     ");

  // 4. KIRIM DATA KE FIREBASE
  if (millis() - timerFirebase >= intervalFirebase) {
    if (statusPeringatan != statusTerakhir || abs(distance - jarakTerakhir) > 3.0) {
      if (WiFi.status() == WL_CONNECTED) {
        HTTPClient http;
        
        // A. UPDATE STATUS SEKARANG (PATCH)
        String urlNow = FIREBASE_HOST + "/BanjirRob.json?auth=" + FIREBASE_AUTH;
        http.begin(urlNow);
        http.addHeader("Content-Type", "application/json");
        String payloadNow = "{\"Jarak\":" + String(distance) + ", \"Status\":\"" + statusPeringatan + "\"}";
        int httpResPATCH = http.PATCH(payloadNow);
        http.end();

        // B. TAMBAH LOG RIWAYAT (POST)
        time_t now = time(nullptr); 
        String urlLog = FIREBASE_HOST + "/Riwayat.json?auth=" + FIREBASE_AUTH;
        http.begin(urlLog);
        http.addHeader("Content-Type", "application/json");
        String payloadLog = "{\"Waktu\":" + String(now) + ", \"Jarak\":" + String(distance) + "}";
        int httpResPOST = http.POST(payloadLog);
        http.end();

        if (httpResPATCH > 0 || httpResPOST > 0) {
          statusTerakhir = statusPeringatan;
          jarakTerakhir = distance;
          timerFirebase = millis(); 
        }
      }
    }
  }

  delay(200); 
}

void updateIndikator(int h, int k, int m, int b) {
  digitalWrite(LED_HIJAU, h);
  digitalWrite(LED_KUNING, k);
  digitalWrite(LED_MERAH, m);
  digitalWrite(BUZZER_PIN, b);
}