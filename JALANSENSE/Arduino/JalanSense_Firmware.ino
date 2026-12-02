#include <Wire.h>
#include <SPI.h>
#include <SD.h>
#include <Adafruit_MPU6050.h>
#include <Adafruit_Sensor.h>
#include <LiquidCrystal_I2C.h>
#include <math.h>
#include <stdint.h>

Adafruit_MPU6050 mpu;
LiquidCrystal_I2C lcd(0x27, 16, 2);

const int CS_PIN = 10;
const int BUTTON_PIN = 2;

const unsigned long INTERVAL_BACA = 50;
const unsigned long INTERVAL_NORMAL = 1000;
const unsigned long INTERVAL_ABNORMAL = 100;
const unsigned long DEBOUNCE = 50;

const float BATAS_SEDANG = 2.0;
const float BATAS_BERAT = 4.0;
const float GRAVITASI = 9.81;

bool sistemAktif = false;
bool sdSiap = false;

unsigned long waktuBaca = 0;
unsigned long waktuSimpan = 0;

float ax = 0, ay = 0, az = 0, getaran = 0;
int statusSekarang = 0;
int statusSebelumnya = -1;

char namaJalan[32] = "";
long jarakJalanMeter = 0;
char namaFileBin[14] = "JALAN01.BIN";
char namaFileTxt[14] = "JALAN01.TXT";
uint8_t modeInput = 0;

struct __attribute__((packed)) DataBiner {
  uint32_t waktu;
  int16_t ax;
  int16_t ay;
  int16_t az;
  uint16_t getaran;
  uint8_t status;
};

DataBiner data;
File fileBIN;

void tampilLCD(const char* baris1, const char* baris2) {
  lcd.setCursor(0, 0);
  lcd.print(baris1);
  for (int i = strlen(baris1); i < 16; i++) lcd.print(' ');
  lcd.setCursor(0, 1);
  lcd.print(baris2);
  for (int i = strlen(baris2); i < 16; i++) lcd.print(' ');
}

void siapkanFileBaru() {
  for (int i = 1; i <= 99; i++) {
    sprintf(namaFileBin, "JALAN%02d.BIN", i);
    sprintf(namaFileTxt, "JALAN%02d.TXT", i);
    if (!SD.exists(namaFileBin)) break;
  }

  File mf = SD.open(namaFileTxt, FILE_WRITE);
  if (mf) {
    mf.print(namaJalan);
    mf.print('|');
    mf.println(jarakJalanMeter);
    mf.flush();
    mf.close();
  }
}

bool simpanData() {
  if (!sdSiap) return false;

  data.waktu = millis();
  data.ax = (int16_t)roundf(ax * 100.0);
  data.ay = (int16_t)roundf(ay * 100.0);
  data.az = (int16_t)roundf(az * 100.0);
  data.getaran = (uint16_t)roundf(getaran * 100.0);
  data.status = (uint8_t)statusSekarang;

  fileBIN = SD.open(namaFileBin, FILE_WRITE);
  if (!fileBIN) return false;

  size_t jumlah = fileBIN.write((const uint8_t*)&data, sizeof(DataBiner));
  fileBIN.flush();
  fileBIN.close();
  return (jumlah == sizeof(DataBiner));
}

void bacaSensor() {
  sensors_event_t a, g, temp;
  mpu.getEvent(&a, &g, &temp);

  ax = a.acceleration.x;
  ay = a.acceleration.y;
  az = a.acceleration.z;

  float total = sqrt(ax * ax + ay * ay + az * az);
  getaran = fabs(total - GRAVITASI);

  if (getaran < BATAS_SEDANG) statusSekarang = 0;
  else if (getaran < BATAS_BERAT) statusSekarang = 1;
  else statusSekarang = 2;
}

void tampilkanData() {
  lcd.setCursor(0, 0);
  lcd.print(F("Getaran:"));
  lcd.print(getaran, 1);
  lcd.print(F("    "));

  lcd.setCursor(0, 1);
  if (statusSekarang == 0) lcd.print(F("NORMAL          "));
  else if (statusSekarang == 1) lcd.print(F("RUSAK SEDANG    "));
  else lcd.print(F("RUSAK BERAT     "));
}

void cekTombol() {
  static bool kondisiTerakhir = HIGH;
  static bool kondisiStabil = HIGH;
  static unsigned long waktuDebounce = 0;

  bool pembacaan = digitalRead(BUTTON_PIN);
  if (pembacaan != kondisiTerakhir) {
    waktuDebounce = millis();
    kondisiTerakhir = pembacaan;
  }

  if (millis() - waktuDebounce >= DEBOUNCE) {
    if (pembacaan != kondisiStabil) {
      kondisiStabil = pembacaan;
      if (kondisiStabil == LOW) {
        sistemAktif = !sistemAktif;
        if (sistemAktif) {
          modeInput = 0;
          siapkanFileBaru();
          waktuSimpan = millis();
          statusSebelumnya = -1;
          tampilLCD("JALANSENSE", "PENGUKURAN AKTIF");
          Serial.print(F("MULAI -> "));
          Serial.println(namaFileBin);
        } else {
          tampilLCD("JALANSENSE", "PENGUKURAN STOP");
          Serial.println(F("STOP"));
        }
      }
    }
  }
}

void cekPerintahUSB() {
  if (!Serial.available()) return;

  char cmd[36];
  size_t len = Serial.readBytesUntil('\n', cmd, sizeof(cmd) - 1);
  cmd[len] = '\0';
  while (len > 0 && (cmd[len - 1] == '\r' || cmd[len - 1] == ' ')) {
    cmd[--len] = '\0';
  }
  if (len == 0) return;

  if (strcmp(cmd, "PING") == 0) {
    modeInput = 0;
    Serial.println(F("PONG"));
    return;
  }
  if (strcmp(cmd, "LIST") == 0) {
    modeInput = 0;
    if (sistemAktif) {
      sistemAktif = false;
      tampilLCD("JALANSENSE", "PENGUKURAN STOP");
    }
    File root = SD.open("/");
    if (!root) {
      SD.end();
      delay(50);
      if (SD.begin(SPI_QUARTER_SPEED, CS_PIN)) root = SD.open("/");
    }
    if (!root) {
      Serial.println(F("ERR:SD_GAGAL"));
      return;
    }

    root.rewindDirectory();
    File entry = root.openNextFile();
    while (entry) {
      if (!entry.isDirectory()) {
        const char* nm = entry.name();
        if (nm[0] == '/') nm++;
        size_t nlen = strlen(nm);
        if (nlen > 4 && strcasecmp(nm + nlen - 4, ".BIN") == 0) {
          Serial.print(F("FILE:"));
          Serial.print(nm);
          Serial.print(':');
          Serial.println(entry.size());
        }
      }
      entry.close();
      entry = root.openNextFile();
    }
    root.close();
    Serial.println(F("END_LIST"));
    return;
  }
  if (strncmp(cmd, "META ", 5) == 0) {
    char txtFile[16];
    strncpy(txtFile, cmd + 5, sizeof(txtFile) - 1);
    txtFile[sizeof(txtFile) - 1] = '\0';
    char* dot = strrchr(txtFile, '.');
    if (dot) strcpy(dot, ".TXT");

    File mf = SD.open(txtFile, FILE_READ);
    if (mf) {
      Serial.print(F("META:"));
      while (mf.available()) {
        char c = mf.read();
        if (c == '\r' || c == '\n') break;
        Serial.write(c);
      }
      Serial.println();
      mf.close();
    } else {
      Serial.println(F("META:|0"));
    }
    return;
  }
  if (strncmp(cmd, "GET ", 4) == 0) {
    File f = SD.open(cmd + 4, FILE_READ);
    if (!f) {
      Serial.println(F("ERR:FILE_NOT_FOUND"));
      return;
    }
    Serial.print(F("SIZE:"));
    Serial.println(f.size());
    delay(20);

    uint8_t buf[64];
    while (f.available()) {
      size_t n = f.read(buf, sizeof(buf));
      Serial.write(buf, n);
    }
    f.close();
    return;
  }

  if (strcasecmp(cmd, "INPUT") == 0) {
    if (sistemAktif) {
      sistemAktif = false;
    }
    modeInput = 1;
    tampilLCD("INPUT NAMA JALAN", "KETIK DI SERIAL");
    Serial.println(F("Masukkan Nama Jalan lalu Enter:"));
    return;
  }

  if (!sistemAktif && modeInput == 1) {
    strncpy(namaJalan, cmd, sizeof(namaJalan) - 1);
    namaJalan[sizeof(namaJalan) - 1] = '\0';
    modeInput = 2;
    tampilLCD("INPUT JARAK (M)", "KETIK DI SERIAL");
    Serial.print(F("Nama Jalan: "));
    Serial.println(namaJalan);
    Serial.println(F("Masukkan Jarak Jalan (meter) lalu Enter:"));
  }
  else if (!sistemAktif && modeInput == 2) {
    long j = atol(cmd);
    if (j <= 0) {
      Serial.println(F("Angka tidak valid. Masukkan Jarak (meter):"));
      return;
    }
    jarakJalanMeter = j;
    modeInput = 0;
    tampilLCD("JALANSENSE SIAP", "TEKAN TOMBOL");
    Serial.print(F("Jarak: "));
    Serial.print(jarakJalanMeter);
    Serial.println(F(" m. SIAP! Tekan tombol D2 untuk merekam."));
  }
}

void setup() {
  Serial.begin(9600);
  pinMode(BUTTON_PIN, INPUT_PULLUP);
  pinMode(CS_PIN, OUTPUT);
  digitalWrite(CS_PIN, HIGH);

  lcd.init();
  lcd.backlight();
  tampilLCD("CEK SENSOR MPU", "");

  Wire.begin();
  if (!mpu.begin()) {
    tampilLCD("MPU6050 ERROR", "CEK KABEL");
    while (1);
  }

  mpu.setAccelerometerRange(MPU6050_RANGE_4_G);
  mpu.setFilterBandwidth(MPU6050_BAND_21_HZ);

  tampilLCD("CEK MICROSD", "");
  SPI.begin();

  if (!SD.begin(SPI_QUARTER_SPEED, CS_PIN)) {
    tampilLCD("MICROSD ERROR", "CEK KARTU");
    while (1);
  }

  sdSiap = true;
  tampilLCD("JALANSENSE SIAP", "TEKAN TOMBOL");
  Serial.println(F("READY"));
}

void loop() {
  cekTombol();
  cekPerintahUSB();

  if (!sistemAktif) {
    return;
  }

  unsigned long sekarang = millis();

  if (sekarang - waktuBaca >= INTERVAL_BACA) {
    waktuBaca = sekarang;
    bacaSensor();
    tampilkanData();

    if (statusSekarang != statusSebelumnya) {
      simpanData();
      statusSebelumnya = statusSekarang;
      waktuSimpan = sekarang;
    } else {
      unsigned long interval =
        (statusSekarang == 0)
        ? INTERVAL_NORMAL
        : INTERVAL_ABNORMAL;

      if (sekarang - waktuSimpan >= interval) {
        simpanData();
        waktuSimpan = sekarang;
      }
    }
  }
}
