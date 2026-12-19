# Baca Gas Knalpot MQ-7 — ESP32 + MQ-7 + OLED

Knalpot motormu lolos uji emisi? Alat kecil ini membantu cek awal
kadar karbon monoksida (CO) gas knalpot di rumah: sensor MQ-7
membaca CO, ESP32 mengubahnya menjadi perkiraan ppm, dan hasilnya
tampil di layar OLED. Lewat ambang peringatan, LED merah menyala
dan buzzer berbunyi putus-putus.

Video YouTube (Short): https://youtube.com/shorts/KgWnIB42UCQ
Video tutorial lengkap: https://www.youtube.com/watch?v=MOnP-qQ24RI
Channel: Sagalana — https://www.youtube.com/@sagalana8347

## Penting: ini BUKAN alat uji emisi resmi

Alat ini **bukan** alat uji emisi resmi dan **tidak bisa**
menyatakan motor lulus atau tidak lulus uji emisi. Sensor MQ-7
hanya membaca karbon monoksida (CO) secara indikatif/kualitatif.
Uji emisi resmi memakai alat terkalibrasi dan mengukur gas lain
juga, misalnya HC. Angka ppm di layar adalah **perkiraan** dari
kurva Rs/R0 sensor, bukan hasil ukur terkalibrasi. Pakai alat ini
hanya untuk cek awal sebelum ke bengkel atau uji resmi.

Keselamatan: ukur hanya di ruang terbuka. Jangan menghirup gas
knalpot dan jangan mendekatkan wajah ke knalpot. CO tidak
berwarna dan tidak berbau, tetapi beracun.

## Cara kerja

1. Modul MQ-7 diberi makan 5 volt (heater sensor butuh 5 volt).
   Keluaran analog AO (0–5 volt) diturunkan pembagi resistor
   10k seri + 20k ke GND, rasionya 20/(10+20) = 2/3, sehingga
   tegangan di node ADC maksimal 3,33 volt — aman untuk GPIO34
   ESP32 yang maksimal 3,3 volt.
2. ESP32 membaca tegangan node, mengembalikan tegangan AO,
   lalu menghitung resistansi sensor Rs dari resistor beban (RL)
   di modul: Rs = RL × (5 − V_AO) / V_AO.
3. Perkiraan ppm dihitung dari kurva pangkat MQ-7:
   ppm = 99,042 × (Rs/R0)^(−1,518). R0 didapat dari kalibrasi
   udara bersih: di udara bersih Rs/R0 kira-kira 27,5, jadi
   R0 = Rs_udara_bersih / 27,5. Hasil kalibrasi disimpan di
   memori NVS ESP32.
4. OLED SSD1306 menampilkan perkiraan ppm, rasio Rs/R0, dan
   status. Bila perkiraan melewati ambang 100 ppm, LED merah
   menyala dan buzzer berbunyi 150 ms tiap 1 detik.

## Wiring

| Dari | Ke | Catatan |
| --- | --- | --- |
| Modul MQ-7 VCC / GND | rel 5V / GND bersama | heater wajib 5 volt |
| Modul MQ-7 AO | resistor 10k → node → GPIO34 | node juga ke resistor 20k → GND (pembagi 2/3) |
| OLED SSD1306 VCC / GND | 3V3 / GND | I2C alamat 0x3C |
| OLED SDA / SCL | GPIO21 / GPIO22 | bus I2C |
| Buzzer aktif (+) / (−) | rel 5V / kolektor 2N2222 | emitor 2N2222 ke GND |
| Basis 2N2222 | GPIO25 lewat resistor 1k | saklar buzzer |
| LED merah anoda / katoda | GPIO26 lewat resistor 220 ohm / GND | peringatan CO tinggi |
| Tombol kalibrasi | GPIO32 ke GND | pull-up internal, debounce 40 ms |
| ESP32 VIN / GND | rel 5V / GND bersama | semua ground disatukan |

Pin DO modul MQ-7 (bila ada) tidak disambung. Skema lengkap:
`schematic.png` di repo ini.

## Kalibrasi dan pemakaian

1. Nyalakan alat di udara bersih, jauh dari knalpot. Tunggu
   pemanasan sensor 3 menit (hitung mundur tampil di OLED;
   sensor MQ baru juga butuh masa burn-in yang jauh lebih lama
   sebelum angkanya stabil).
2. Tekan tombol kalibrasi sekali di udara bersih. R0 dihitung
   dan disimpan; OLED berubah menjadi "terkalibrasi".
3. Ukur di ruang terbuka dengan jarak yang konsisten dari
   knalpot, tanpa mendekatkan wajah. Jarak dan aliran udara
   mengubah angka, jadi bandingkan hanya pengukuran dengan
   cara yang sama.
4. Sesuaikan `R_BEBAN_MODUL_OHM` di sketch dengan resistor
   beban modul MQ-7 milikmu (umumnya 10 kohm; cek tulisan di
   PCB modul), karena angka ppm ikut bergeser bila RL berbeda.
   Ambang peringatan diatur lewat `AMBANG_PERINGATAN_PPM`.

## Konfigurasi di sketch

Semua pengaturan ada di bagian atas `BacaGasKnalpotMq7.ino`:
pin, alamat OLED, nilai pembagi dan RL, konstanta kurva,
ambang peringatan, waktu pemanasan, dan pola bunyi buzzer.
Tidak ada placeholder tersembunyi.

## Verifikasi

- Compile terverifikasi dengan arduino-cli 1.6.0, board ESP32
  Dev Module, ESP32 core 4.0.0: sketch 348.301 byte (26%
  flash), RAM global 24.928 byte (7%).
- Library: Adafruit SSD1306 2.5.18, Adafruit GFX 2.0.0, dan
  Adafruit BusIO 1.17.4 (zip di folder `libraries/`).
- Status jujur: desain dan kode terverifikasi compile, belum
  dites fisik sebagai satu alat jadi. Angka ppm wajib
  dikalibrasi di udara bersih dan tetap hanya perkiraan
  indikatif, bukan pengganti uji emisi resmi.

## Lisensi

MIT — lihat `LICENSE`.
