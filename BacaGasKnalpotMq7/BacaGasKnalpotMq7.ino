/*
 * Baca Gas Knalpot MQ-7 - ESP32 + MQ-7 + OLED SSD1306
 *
 * Video YouTube (Short): https://youtube.com/shorts/KgWnIB42UCQ
 * Video tutorial lengkap: https://www.youtube.com/watch?v=MOnP-qQ24RI
 * Channel: Sagalana - https://www.youtube.com/@sagalana8347
 *
 * PENTING - KEJUJURAN ALAT:
 * Alat ini BUKAN alat uji emisi resmi dan TIDAK bisa menyatakan
 * motor lulus atau tidak lulus uji emisi. Sensor MQ-7 hanya
 * membaca karbon monoksida (CO) secara indikatif. Uji emisi resmi
 * memakai alat terkalibrasi dan mengukur gas lain juga (mis. HC).
 * Alat ini hanya untuk cek awal kadar CO knalpot sebelum ke
 * bengkel atau uji resmi. Angka ppm di layar adalah PERKIRAAN
 * dari kurva Rs/R0, bukan hasil ukur terkalibrasi.
 *
 * KESELAMATAN: ukur hanya di ruang terbuka. Jangan menghirup gas
 * knalpot dan jangan mendekatkan wajah ke knalpot. CO tidak
 * berwarna dan tidak berbau, tetapi beracun.
 *
 * Wiring (persis schematic.png):
 *   Modul MQ-7 VCC  -> 5V (heater sensor butuh 5 volt)
 *   Modul MQ-7 GND  -> GND bersama
 *   Modul MQ-7 AO   -> resistor 10k -> node -> GPIO34 (ADC)
 *                      node -> resistor 20k -> GND
 *                      (pembagi 20/(10+20) = 2/3, AO maks 5 V
 *                       menjadi maks 3,33 V, aman untuk ADC ESP32)
 *   OLED SSD1306    -> VCC 3V3, GND, SDA GPIO21, SCL GPIO22
 *   Buzzer aktif    -> (+) 5V, (-) kolektor transistor 2N2222,
 *                      emitor ke GND, basis dari GPIO25 lewat 1k
 *   LED merah       -> GPIO26 lewat resistor 220 ohm, katoda GND
 *   Tombol kalibrasi-> GPIO32 ke GND (pull-up internal)
 *   Pin DO modul MQ-7 (bila ada) tidak disambung.
 *
 * Library: Adafruit SSD1306 + Adafruit GFX + Adafruit BusIO
 * (zip-nya ada di folder libraries/ repo ini).
 */

#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Preferences.h>
#include <math.h>

// ===================== KONFIGURASI =====================
// Pin
constexpr uint8_t PIN_SENSOR_ADC   = 34;  // node pembagi AO MQ-7
constexpr uint8_t PIN_OLED_SDA     = 21;
constexpr uint8_t PIN_OLED_SCL     = 22;
constexpr uint8_t PIN_BUZZER_BASIS = 25;  // basis 2N2222 lewat 1k
constexpr uint8_t PIN_LED_MERAH    = 26;  // lewat resistor 220 ohm
constexpr uint8_t PIN_TOMBOL_KAL   = 32;  // ke GND, pull-up internal

// OLED SSD1306 128x64 alamat I2C umum 0x3C (sebagian modul 0x3D)
constexpr uint8_t  ALAMAT_OLED   = 0x3C;
constexpr int16_t  LEBAR_OLED    = 128;
constexpr int16_t  TINGGI_OLED   = 64;

// Rangkaian sensor
constexpr float TEGANGAN_SENSOR_V = 5.0f;    // VCC modul MQ-7
constexpr float R_PEMBAGI_ATAS_OHM  = 10000.0f;  // AO ke node ADC
constexpr float R_PEMBAGI_BAWAH_OHM = 20000.0f;  // node ADC ke GND
// Resistor beban (RL) di modul MQ-7. Nilai umum modul pasaran
// 10 kohm; sesuaikan dengan modulmu (cek tulisan di PCB modul
// atau ukur), karena angka ppm ikut bergeser bila RL berbeda.
constexpr float R_BEBAN_MODUL_OHM   = 10000.0f;

// Kurva MQ-7 (pendekatan datasheet, model pangkat):
//   ppm = KURVA_A * (Rs / R0) ^ KURVA_B
// Di udara bersih Rs/R0 kira-kira 27,5, jadi saat kalibrasi
// R0 = Rs_udara_bersih / 27,5.
constexpr float KURVA_A            = 99.042f;
constexpr float KURVA_B            = -1.518f;
constexpr float RASIO_UDARA_BERSIH = 27.5f;
constexpr float R0_AWAL_OHM        = 10000.0f;  // sebelum kalibrasi

// Perilaku alat
constexpr float    AMBANG_PERINGATAN_PPM = 100.0f;  // perkiraan
constexpr uint32_t PEMANASAN_MS   = 180000;  // 3 menit pemanasan
constexpr uint32_t JEDA_BACA_MS   = 500;     // baca sensor 2x/detik
constexpr uint8_t  JUMLAH_SAMPEL  = 16;      // rata-rata ADC
constexpr uint32_t DEBOUNCE_MS    = 40;
constexpr uint32_t BUZZER_NYALA_MS = 150;    // bunyi putus-putus
constexpr uint32_t BUZZER_PERIODE_MS = 1000;
constexpr uint32_t BAUD_SERIAL    = 115200;

// ===================== STATE =====================
Adafruit_SSD1306 oled(LEBAR_OLED, TINGGI_OLED, &Wire, -1);
Preferences penyimpanan;

float    r0Ohm = R0_AWAL_OHM;
bool     sudahKalibrasi = false;
uint32_t waktuMulaiMs = 0;
uint32_t bacaTerakhirMs = 0;
bool     tombolTerakhir = HIGH;
uint32_t tombolBerubahMs = 0;
bool     kalibrasiDiminta = false;
bool     tombolSudahDiproses = false;
bool     peringatanAktif = false;

// ===================== FUNGSI BANTU =====================
// Tegangan di pin ADC (node pembagi), rata-rata beberapa sampel
// supaya angka tidak meloncat-loncat.
float bacaTeganganAdcVolt() {
  uint32_t totalMv = 0;
  for (uint8_t i = 0; i < JUMLAH_SAMPEL; i++) {
    totalMv += analogReadMilliVolts(PIN_SENSOR_ADC);
    delay(2);
  }
  return (totalMv / (float)JUMLAH_SAMPEL) / 1000.0f;
}

// Kembalikan tegangan AO modul dari tegangan node pembagi:
// V_node = V_AO * R_bawah / (R_atas + R_bawah).
float teganganAoVolt(float vNode) {
  return vNode * (R_PEMBAGI_ATAS_OHM + R_PEMBAGI_BAWAH_OHM)
         / R_PEMBAGI_BAWAH_OHM;
}

// Resistansi sensor Rs dari pembagi di dalam modul:
// V_AO = Vc * RL / (Rs + RL)  ->  Rs = RL * (Vc - V_AO) / V_AO.
float hitungRsOhm(float vAo) {
  if (vAo <= 0.01f) return 1.0e7f;          // AO nyaris nol: Rs besar
  if (vAo >= TEGANGAN_SENSOR_V) return 1.0f; // AO jenuh
  return R_BEBAN_MODUL_OHM * (TEGANGAN_SENSOR_V - vAo) / vAo;
}

// Perkiraan ppm CO dari kurva pangkat Rs/R0 (indikatif saja).
float perkiraanPpm(float rsOhm) {
  float rasio = rsOhm / r0Ohm;
  if (rasio <= 0.0f) return 0.0f;
  return KURVA_A * powf(rasio, KURVA_B);
}

bool pemanasanSelesai() {
  return (millis() - waktuMulaiMs) >= PEMANASAN_MS;
}

// Kalibrasi R0 di udara bersih: rata-ratakan Rs lalu bagi rasio
// udara bersih. Hasil disimpan di NVS supaya awet saat mati.
void kalibrasiUdaraBersih() {
  float totalRs = 0.0f;
  const uint8_t putaran = 20;
  for (uint8_t i = 0; i < putaran; i++) {
    totalRs += hitungRsOhm(teganganAoVolt(bacaTeganganAdcVolt()));
  }
  float rsBersih = totalRs / putaran;
  r0Ohm = rsBersih / RASIO_UDARA_BERSIH;
  sudahKalibrasi = true;
  penyimpanan.begin("mq7", false);
  penyimpanan.putFloat("r0", r0Ohm);
  penyimpanan.end();
  Serial.printf("Kalibrasi: Rs udara bersih %.0f ohm, R0 %.0f ohm\n",
                rsBersih, r0Ohm);
}

void tampilOled(float ppm, float rasio, bool peringatan) {
  oled.clearDisplay();
  oled.setTextColor(SSD1306_WHITE);
  oled.setTextSize(1);
  oled.setCursor(0, 0);
  oled.println("CO KNALPOT (perkiraan)");
  oled.setTextSize(3);
  oled.setCursor(0, 14);
  if (ppm >= 1000.0f) oled.printf("%.0f", ppm);
  else if (ppm >= 100.0f) oled.printf("%.0f", ppm);
  else oled.printf("%.1f", ppm);
  oled.setTextSize(1);
  oled.print(" ppm");
  oled.setCursor(0, 42);
  oled.printf("Rs/R0 %.2f  %s", rasio,
              sudahKalibrasi ? "terkalibrasi" : "BELUM kalibrasi");
  oled.setCursor(0, 54);
  if (!pemanasanSelesai()) {
    uint32_t sisaDetik = (PEMANASAN_MS - (millis() - waktuMulaiMs)) / 1000;
    oled.printf("Pemanasan... %lu dtk", (unsigned long)sisaDetik);
  } else if (peringatan) {
    oled.print("CO TINGGI! Jauhi knalpot");
  } else {
    oled.print("Bukan uji emisi resmi");
  }
  oled.display();
}

// Peringatan: LED merah menyala tetap, buzzer berbunyi
// putus-putus (150 ms tiap 1 detik) selama CO tinggi.
void aturPeringatan(bool aktif) {
  digitalWrite(PIN_LED_MERAH, aktif ? HIGH : LOW);
  bool buzzerNyala = aktif &&
      ((millis() % BUZZER_PERIODE_MS) < BUZZER_NYALA_MS);
  digitalWrite(PIN_BUZZER_BASIS, buzzerNyala ? HIGH : LOW);
}

// Tombol kalibrasi dengan debounce; satu tekanan = satu permintaan.
void bacaTombol() {
  bool sekarang = digitalRead(PIN_TOMBOL_KAL);
  if (sekarang != tombolTerakhir) {
    tombolBerubahMs = millis();
    tombolTerakhir = sekarang;
  }
  if (sekarang == LOW && (millis() - tombolBerubahMs) >= DEBOUNCE_MS
      && !tombolSudahDiproses) {
    kalibrasiDiminta = true;
    tombolSudahDiproses = true;  // sekali per tekanan, walau ditahan
  }
  if (sekarang == HIGH) tombolSudahDiproses = false;
}

// ===================== SETUP & LOOP =====================
void setup() {
  Serial.begin(BAUD_SERIAL);
  waktuMulaiMs = millis();

  pinMode(PIN_BUZZER_BASIS, OUTPUT);
  pinMode(PIN_LED_MERAH, OUTPUT);
  pinMode(PIN_TOMBOL_KAL, INPUT_PULLUP);
  digitalWrite(PIN_BUZZER_BASIS, LOW);
  digitalWrite(PIN_LED_MERAH, LOW);

  analogReadResolution(12);
  analogSetPinAttenuation(PIN_SENSOR_ADC, ADC_11db);

  // Ambil R0 hasil kalibrasi sebelumnya bila ada.
  penyimpanan.begin("mq7", true);
  float r0Tersimpan = penyimpanan.getFloat("r0", 0.0f);
  penyimpanan.end();
  if (r0Tersimpan > 0.0f) {
    r0Ohm = r0Tersimpan;
    sudahKalibrasi = true;
  }

  Wire.begin(PIN_OLED_SDA, PIN_OLED_SCL);
  if (!oled.begin(SSD1306_SWITCHCAPVCC, ALAMAT_OLED)) {
    Serial.println("OLED tidak ditemukan, cek wiring I2C/alamat 0x3C");
  } else {
    oled.clearDisplay();
    oled.setTextColor(SSD1306_WHITE);
    oled.setTextSize(1);
    oled.setCursor(0, 0);
    oled.println("Baca Gas Knalpot MQ-7");
    oled.println("Bukan uji emisi resmi.");
    oled.println("Pemanasan sensor...");
    oled.display();
  }
  Serial.println("Mulai. Panaskan sensor, kalibrasi di udara bersih.");
}

void loop() {
  bacaTombol();
  aturPeringatan(peringatanAktif);  // pola bunyi jalan tiap loop

  if (kalibrasiDiminta) {
    kalibrasiDiminta = false;
    if (pemanasanSelesai()) {
      kalibrasiUdaraBersih();
    } else {
      Serial.println("Tunggu pemanasan selesai sebelum kalibrasi.");
    }
  }

  uint32_t sekarang = millis();
  if (sekarang - bacaTerakhirMs < JEDA_BACA_MS) return;
  bacaTerakhirMs = sekarang;

  float vNode = bacaTeganganAdcVolt();
  float vAo = teganganAoVolt(vNode);
  float rs = hitungRsOhm(vAo);
  float rasio = rs / r0Ohm;
  float ppm = perkiraanPpm(rs);

  bool peringatan = pemanasanSelesai() && (ppm >= AMBANG_PERINGATAN_PPM);
  peringatanAktif = peringatan;
  tampilOled(ppm, rasio, peringatan);

  Serial.printf("AO %.2f V | Rs %.0f ohm | Rs/R0 %.2f | "
                "CO perkiraan %.1f ppm%s\n",
                vAo, rs, rasio, ppm,
                peringatan ? " | PERINGATAN" : "");
}
