#include <ModbusMaster.h>
#include <Arduino.h>
#include "BluetoothSerial.h"
#include "Adafruit_GFX.h"
#include "Adafruit_SSD1306.h"
#include "Wire.h"
#include "Fertilizer.h"
#include "StatusBar.h"

unsigned long timeRun;

// =====================================================
// KONFIGURASI BATERAI
// =====================================================
#define BATT_PIN 34

// Divider baterai 2S: R1 = 100k, R2 = 47k
// B+ baterai -> R1 100k -> titik ADC -> R2 47k -> GND
#define BATT_R1 100000.0
#define BATT_R2 47000.0
#define ADC_REF_VOLTAGE 3.3
#define ADC_MAX_VALUE 4095.0

// Faktor kalibrasi tegangan baterai
// Karena di PCB kamu saat 7.80V sempat terbaca lebih rendah,
// maka diberi koreksi 1.05.
// Jika nanti Serial Monitor menampilkan tegangan terlalu tinggi/rendah,
// ubah angka ini sedikit, misalnya 1.03, 1.06, 1.08.
#define BATT_VOLTAGE_CALIBRATION 1.05

// Batas ideal baterai 2S Li-ion / LiPo
// 8.00V - 8.40V = 4 bar
// 7.50V - 7.99V = 3 bar
// 7.00V - 7.49V = 2 bar
// 6.40V - 6.99V = 1 bar
// <= 6.40V       = 0 bar / kosong
#define BATT_FULL_VOLTAGE  8.00
#define BATT_75_VOLTAGE    7.50
#define BATT_50_VOLTAGE    7.00
#define BATT_25_VOLTAGE    6.40

#define BATTERY_PRINT_INTERVAL 1000UL
unsigned long lastBatteryPrint = 0;

// =====================================================
// KONFIGURASI BT SERIAL
// =====================================================
#if !defined(CONFIG_BT_ENABLED) || !defined(CONFIG_BLUEDROID_ENABLED)
#error Bluetooth is not enabled! Please run `make menuconfig` to enable it.
#endif

BluetoothSerial BlueSerial;
#define BLUETOOH_ID "Pupukin_ITQ2B"

bool isConnected = false;
String receivedData;

// =====================================================
// KONFIGURASI OLED
// =====================================================
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
Adafruit_SSD1306 oled(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);

// =====================================================
// KONFIGURASI MAX485
// =====================================================
ModbusMaster modbus;

#define TX_PIN 17
#define RX_PIN 16
#define DERE_PIN 19
#define NPN_PIN 15
#define DELAY_READING 1000

const uint8_t NIT = 0x1E;
const uint8_t PHO = 0x1F;
const uint8_t POT = 0x20;

float nit_val = 0;
float pho_val = 0;
float pot_val = 0;

// Variabel akumulasi untuk mode rekomendasi
float rec_nit = 0;
float rec_pho = 0;
float rec_pot = 0;

// Variabel Global
unsigned long lastTime1;
uint8_t sensorState = 0;
uint8_t mode = 1;
uint8_t recIteration = 0;

uint8_t cropSelection = 0;
uint8_t locSelection = 0;
uint8_t andisolSelection = 0;

Recomendation rek;

// =====================================================
// RS485 CONTROL
// =====================================================
void preTrasmit() {
    digitalWrite(DERE_PIN, HIGH);
}

void postTrasmit() {
    digitalWrite(DERE_PIN, LOW);
}

void resetRecommendationBuffer() {
    rec_nit = 0;
    rec_pho = 0;
    rec_pot = 0;
    recIteration = 0;
    sensorState = 0;
}

// =====================================================
// BACA SENSOR NPK
// =====================================================
uint16_t readNPK(uint16_t address) {
    uint16_t result = modbus.readHoldingRegisters(address, 1);

    if (result != modbus.ku8MBSuccess) {
        Serial.println("!Sensor Tidak Terbaca");
        return 0;
    }

    return modbus.getResponseBuffer(0);
}

// =====================================================
// FUNGSI BATERAI
// =====================================================
uint16_t readBatteryAdc() {
    const uint8_t sampleCount = 20;
    uint32_t total = 0;

    for (uint8_t i = 0; i < sampleCount; i++) {
        total += analogRead(BATT_PIN);
        delayMicroseconds(200);
    }

    return total / sampleCount;
}

float adcToBatteryVoltage(uint16_t adcValue) {
    float adcVoltage = ((float)adcValue / ADC_MAX_VALUE) * ADC_REF_VOLTAGE;
    float batteryVoltage = adcVoltage * ((BATT_R1 + BATT_R2) / BATT_R2);

    // Koreksi kalibrasi agar hasil mendekati tegangan asli P+ dan P-
    batteryVoltage = batteryVoltage * BATT_VOLTAGE_CALIBRATION;

    return batteryVoltage;
}

uint8_t getBatteryBars(uint16_t adcValue) {
    float batteryVoltage = adcToBatteryVoltage(adcValue);

    if (batteryVoltage >= BATT_FULL_VOLTAGE) {
        return 4;
    } else if (batteryVoltage >= BATT_75_VOLTAGE) {
        return 3;
    } else if (batteryVoltage >= BATT_50_VOLTAGE) {
        return 2;
    } else if (batteryVoltage >= BATT_25_VOLTAGE) {
        return 1;
    } else {
        return 0;
    }
}

uint8_t getBatteryPercentFromBars(uint8_t bars) {
    switch (bars) {
        case 4: return 100;
        case 3: return 75;
        case 2: return 50;
        case 1: return 25;
        default: return 0;
    }
}

const char* getBatteryIconName(uint8_t bars) {
    switch (bars) {
        case 4: return "batteryFull";
        case 3: return "batteryThreeQuarter";
        case 2: return "batteryHalf";
        case 1: return "batteryQuarter";
        default: return "batteryEmpty";
    }
}

void printBatteryStatus(uint16_t adcValue) {
    uint8_t bars = getBatteryBars(adcValue);
    uint8_t percent = getBatteryPercentFromBars(bars);
    float batteryVoltage = adcToBatteryVoltage(adcValue);

    Serial.println();
    Serial.println("==============================================");
    Serial.println("=== STATUS BATERAI OLED ===");
    Serial.println("==============================================");
    Serial.printf("ADC baterai        : %u\n", adcValue);
    Serial.printf("Tegangan baterai   : %.2f V\n", batteryVoltage);
    Serial.printf("Kalibrasi tegangan : %.2f\n", BATT_VOLTAGE_CALIBRATION);
    Serial.printf("Estimasi persen    : %u %%\n", percent);
    Serial.printf("OLED harus tampil  : %u / 4 bar\n", bars);
    Serial.printf("Icon OLED dipakai  : %s\n", getBatteryIconName(bars));

    if (bars == 4) {
        Serial.println("Keterangan         : Baterai penuh / sangat baik");
    } else if (bars == 3) {
        Serial.println("Keterangan         : Baterai sekitar 75%");
    } else if (bars == 2) {
        Serial.println("Keterangan         : Baterai sekitar 50%");
    } else if (bars == 1) {
        Serial.println("Keterangan         : Baterai lemah, sebaiknya segera dicas");
    } else {
        Serial.println("Keterangan         : Baterai kosong / wajib dicas");
    }

    Serial.println("==============================================");
    Serial.println();
}

// =====================================================
// STATUS BAR OLED
// =====================================================
void drawStatusBar() {
    uint16_t battLevel = readBatteryAdc();
    uint8_t batteryBars = getBatteryBars(battLevel);

    if (isConnected) {
        oled.drawBitmap(
            98,
            13,
            bluetoothOn,
            STATUSBAR_BLUETOOTH_WIDTH,
            STATUSBAR_BLUETOOTH_HEIGHT,
            WHITE
        );
    } else {
        oled.drawBitmap(
            98,
            13,
            bluetoothOff,
            STATUSBAR_BLUETOOTH_WIDTH,
            STATUSBAR_BLUETOOTH_HEIGHT,
            WHITE
        );
    }

    // Status baterai berdasarkan jumlah bar
    if (batteryBars == 4) {
        oled.drawBitmap(96, 0, batteryFull, STATUSBAR_BATTERY_WIDTH, STATUSBAR_BATTERY_HEIGHT, WHITE);
    } else if (batteryBars == 3) {
        oled.drawBitmap(96, 0, batteryThreeQuarter, STATUSBAR_BATTERY_WIDTH, STATUSBAR_BATTERY_HEIGHT, WHITE);
    } else if (batteryBars == 2) {
        oled.drawBitmap(96, 0, batteryHalf, STATUSBAR_BATTERY_WIDTH, STATUSBAR_BATTERY_HEIGHT, WHITE);
    } else if (batteryBars == 1) {
        oled.drawBitmap(96, 0, batteryQuarter, STATUSBAR_BATTERY_WIDTH, STATUSBAR_BATTERY_HEIGHT, WHITE);
    } else {
        oled.drawBitmap(96, 0, batteryEmpty, STATUSBAR_BATTERY_WIDTH, STATUSBAR_BATTERY_HEIGHT, WHITE);
    }

    // Tampilkan status baterai di Serial Monitor
    // Dibuat interval supaya Serial Monitor tidak terlalu penuh
    if (millis() - lastBatteryPrint >= BATTERY_PRINT_INTERVAL) {
        printBatteryStatus(battLevel);
        lastBatteryPrint = millis();
    }
}

// =====================================================
// PROGRESS BAR OLED
// =====================================================
void drawProgress(uint8_t progress) {
    switch (progress) {
        case 0:
            oled.drawBitmap(0, 49, progressBar0, PROGRESS_WIDTH, PROGRESS_HEIGHT, WHITE);
            break;

        case 1:
            oled.drawBitmap(0, 49, progressBar1, PROGRESS_WIDTH, PROGRESS_HEIGHT, WHITE);
            break;

        case 2:
            oled.drawBitmap(0, 49, progressBar2, PROGRESS_WIDTH, PROGRESS_HEIGHT, WHITE);
            break;

        case 3:
            oled.drawBitmap(0, 49, progressBar3, PROGRESS_WIDTH, PROGRESS_HEIGHT, WHITE);
            break;
    }

    oled.display();
}

// =====================================================
// Serial Monitor untuk 4.3.2 Pengujian Konversi Nilai
// =====================================================
// Fungsi ini hanya menampilkan proses konversi:
// sensor mg/kg -> kadar unsur g/m2 -> dosis pupuk ekuivalen g/m2
// Data ini bisa kamu pakai untuk Tabel 4.x Pengujian Konversi Nilai.
void printPengujianKonversiNilai(float avgN, float avgP, float avgK) {
    Serial.println();
    Serial.println("==============================================");
    Serial.println("=== PENGUJIAN KONVERSI NILAI 4.3.2 ===");
    Serial.println("==============================================");

    Serial.print("Jenis tanah     : ");
    if (andisolSelection == 1) {
        Serial.println("Andisol");
    } else {
        Serial.println("Non-Andisol");
    }

    Serial.printf("Kedalaman tanah : %.2f cm\n", DEPTH);
    Serial.printf("Massa jenis     : %.2f g/cm3\n", DENSITY);

    Serial.println();
    Serial.println("Nilai sensor dalam mg/kg:");
    Serial.printf("N = %.2f mg/kg\n", avgN);
    Serial.printf("P = %.2f mg/kg\n", avgP);
    Serial.printf("K = %.2f mg/kg\n", avgK);

    // Konversi mg/kg ke kadar unsur g/m2
    // Rumus:
    // Kadar unsur g/m2 = (Konsentrasi mg/kg x Kedalaman cm x Massa jenis g/cm3) / 100
    float kadarNGm2 = (avgN * DEPTH * DENSITY) / 100.0;
    float kadarPGm2 = (avgP * DEPTH * DENSITY) / 100.0;
    float kadarKGm2 = (avgK * DEPTH * DENSITY) / 100.0;

    Serial.println();
    Serial.println("Konversi mg/kg ke kadar unsur g/m2:");
    Serial.printf("Kadar N = %.2f g/m2\n", kadarNGm2);
    Serial.printf("Kadar P = %.2f g/m2\n", kadarPGm2);
    Serial.printf("Kadar K = %.2f g/m2\n", kadarKGm2);

    // Konversi kadar unsur g/m2 ke dosis pupuk ekuivalen g/m2
    // Urea  mengandung 46% N
    // SP-36 mengandung 15.696% P
    // KCl   mengandung 49.8% K
    float dosisUreaGm2 = (kadarNGm2 * 100.0) / 46.0;
    float dosisSP36Gm2 = (kadarPGm2 * 100.0) / 15.696;
    float dosisKClGm2  = (kadarKGm2 * 100.0) / 49.8;

    Serial.println();
    Serial.println("Konversi kadar unsur ke dosis pupuk ekuivalen g/m2:");
    Serial.printf("Urea  = %.2f g/m2\n", dosisUreaGm2);
    Serial.printf("SP-36 = %.2f g/m2\n", dosisSP36Gm2);
    Serial.printf("KCl   = %.2f g/m2\n", dosisKClGm2);

    Serial.println("==============================================");
    Serial.println("=== SELESAI PENGUJIAN KONVERSI NILAI ===");
    Serial.println("==============================================");
    Serial.println();
}

// =====================================================
// SETUP
// =====================================================
void setup() {
    // Setup PIN dan Bluetooth
    pinMode(DERE_PIN, OUTPUT);
    pinMode(NPN_PIN, OUTPUT);
    pinMode(BATT_PIN, INPUT);

    // Konfigurasi ADC ESP32 untuk pembacaan baterai
    analogReadResolution(12);
    analogSetPinAttenuation(BATT_PIN, ADC_11db);

    Serial.begin(115200);
    BlueSerial.begin(BLUETOOH_ID);

    Serial.println();
    Serial.println("==============================================");
    Serial.println("=== DEVICE START ===");
    Serial.println("==============================================");
    Serial.printf("Bluetooth %s siap untuk pairing\n", BLUETOOH_ID);

    digitalWrite(DERE_PIN, LOW);

    // Setup OLED
    if (!oled.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
        Serial.println(F("Alokasi SSD1306 gagal"));
        for (;;);
    }

    delay(1000);
    oled.clearDisplay();

    oled.setTextSize(2);
    oled.setTextColor(WHITE);
    oled.setCursor(5, 0);
    oled.println("=PUPUKIN=");
    oled.println("Starting..");
    oled.display();

    // Setup MAX485, RS485-to-TTL
    Serial2.begin(9600, SERIAL_8N1, RX_PIN, TX_PIN);

    modbus.begin(1, Serial2);
    modbus.preTransmission(preTrasmit);
    modbus.postTransmission(postTrasmit);

    // Clear Buffer
    Serial.println("Startup");
    digitalWrite(NPN_PIN, LOW);

    readNPK(NIT);
    readNPK(PHO);
    readNPK(POT);

    Serial.println("Buffer Cleared");

    delay(100);
    digitalWrite(NPN_PIN, HIGH);

    // Ready
    Serial.println("Starting Device");

    delay(500);

    lastTime1 = millis();
    mode = 1;
    sensorState = 0;
    resetRecommendationBuffer();

    // Print status baterai pertama kali saat alat menyala
    uint16_t startBattAdc = readBatteryAdc();
    printBatteryStatus(startBattAdc);
}

// =====================================================
// LOOP
// =====================================================
void loop() {
    if (BlueSerial.connected()) {
        if (!isConnected) {
            Serial.println("Bluetooth Terkoneksi!");
            isConnected = true;
            mode = 1;
            sensorState = 0;
            lastTime1 = millis();
        }

        // Terima Data
        if (BlueSerial.available()) {
            receivedData = BlueSerial.readString();
            receivedData.trim();

            Serial.printf("Data Diterima: %s\n", receivedData.c_str());

            // Mode monitoring
            if (receivedData == "m1") {
                mode = 1;
                sensorState = 0;
                lastTime1 = millis();

                // Supaya data rekomendasi lama tidak terbawa
                resetRecommendationBuffer();
            }

            // Mode rekomendasi
            else if (receivedData.startsWith("m2")) {
                // Wajib reset agar hasil rekomendasi sebelumnya tidak ikut terakumulasi
                resetRecommendationBuffer();

                cropSelection = (uint8_t)(receivedData.charAt(3) - '0');
                locSelection = (uint8_t)(receivedData.charAt(5) - '0');
                andisolSelection = (uint8_t)(receivedData.charAt(7) - '0');

                Serial.printf("Crop    : %u\n", cropSelection);
                Serial.printf("Loc     : %u\n", locSelection);
                Serial.printf("Andisol : %u\n", andisolSelection);

                if (andisolSelection == 1) {
                    DENSITY = 0.8;
                } else if (andisolSelection == 0) {
                    DENSITY = 1.3;
                }

                Serial.printf("DENSITY : %.1f\n", DENSITY);

                mode = 2;
                sensorState = 0;
                lastTime1 = millis();

                oled.clearDisplay();
                oled.setCursor(0, 0);
                oled.println("=Rekomen=");
                oled.println("Data :");
                oled.printf("%d / 10", recIteration);

                drawStatusBar();
                oled.display();
            }
        }
    } else {
        if (isConnected) {
            Serial.println("Bluetooth Terputus");
            mode = 1;
            isConnected = false;
            sensorState = 0;
            resetRecommendationBuffer();
        }
    }

    // =========================
    // Mode 1: Monitoring Sensor
    // =========================
    if (mode == 1) {
        if (millis() - lastTime1 > DELAY_READING && sensorState == 0) {
            nit_val = readNPK(NIT);
            sensorState = 1;
            lastTime1 = millis();
            drawProgress(1);
        }

        else if (millis() - lastTime1 > DELAY_READING && sensorState == 1) {
            pho_val = readNPK(PHO);
            sensorState = 2;
            lastTime1 = millis();
            drawProgress(2);
        }

        else if (millis() - lastTime1 > DELAY_READING && sensorState == 2) {
            pot_val = readNPK(POT);
            sensorState = 3;
            lastTime1 = millis();
            drawProgress(3);
        }

        else if (sensorState == 3) {
            // Serial Monitor
            Serial.printf("Monitoring N: %.0f\n", nit_val);
            Serial.printf("Monitoring P: %.0f\n", pho_val);
            Serial.printf("Monitoring K: %.0f\n", pot_val);

            // OLED Display
            oled.clearDisplay();
            oled.setCursor(0, 0);
            oled.printf("N: %.0f \nP: %.0f\nK: %.0f", nit_val, pho_val, pot_val);

            drawStatusBar();
            oled.display();
            drawProgress(0);

            // Kirim Bluetooth
            if (isConnected) {
                BlueSerial.printf("%.0f,%.0f,%.0f", nit_val, pho_val, pot_val);
            }

            // Update Statement
            sensorState = 0;
            lastTime1 = millis();
        }
    }

    // =========================
    // Mode 2: Rekomendasi Pupuk
    // =========================
    else if (mode == 2) {
        // Mengambil 10 sampel
        if (recIteration < 10) {
            if (millis() - lastTime1 > DELAY_READING && sensorState == 0) {
                rec_nit += readNPK(NIT);
                sensorState = 1;
                lastTime1 = millis();
                drawProgress(1);
            }

            else if (millis() - lastTime1 > DELAY_READING && sensorState == 1) {
                rec_pho += readNPK(PHO);
                sensorState = 2;
                lastTime1 = millis();
                drawProgress(2);
            }

            else if (millis() - lastTime1 > DELAY_READING && sensorState == 2) {
                rec_pot += readNPK(POT);
                sensorState = 3;
                lastTime1 = millis();
                drawProgress(3);
            }

            else if (sensorState == 3) {
                recIteration++;

                Serial.printf("Sampel rekomendasi ke-%u selesai\n", recIteration);

                sensorState = 0;
                lastTime1 = millis();

                oled.clearDisplay();
                oled.setCursor(0, 0);
                oled.println("=Rekomen=");
                oled.println("Data :");
                oled.printf("%d / 10", recIteration);

                drawStatusBar();
                oled.display();
                drawProgress(0);
            }
        }

        // Setelah 10 sampel terkumpul
        else {
            timeRun = millis();

            // Rata-rata sampel NPK dalam mg/kg
            float avgN = rec_nit / 10.0;
            float avgP = rec_pho / 10.0;
            float avgK = rec_pot / 10.0;

            Serial.println("Nilai rata-rata NPK yang dipakai rekomendasi (mg/kg):");
            Serial.printf("N: %.1f, P: %.1f, K: %.1f\n", avgN, avgP, avgK);

            // Tambahan khusus untuk data 4.3.2 Pengujian Konversi Nilai
            printPengujianKonversiNilai(avgN, avgP, avgK);

            // Konversi dari mg/kg ke kadar unsur kg/ha
            float kadarN = ppmToDose(avgN);
            float kadarP = ppmToDose(avgP);
            float kadarK = ppmToDose(avgK);

            Serial.println("Konversi NPK ke kadar unsur kg/ha:");
            Serial.printf("N: %.1f kg/ha, P: %.1f kg/ha, K: %.1f kg/ha\n", kadarN, kadarP, kadarK);

            // Konversi kadar unsur ke dosis pupuk ekuivalen kg/ha
            float ureaEquivalent = doseToFertilizer(1, kadarN);
            float sp36Equivalent = doseToFertilizer(2, kadarP);
            float kclEquivalent = doseToFertilizer(3, kadarK);

            Serial.println("Konversi kadar unsur ke dosis pupuk ekuivalen kg/ha:");
            Serial.printf("Urea: %.1f kg/ha, SP36: %.1f kg/ha, KCl: %.1f kg/ha\n", ureaEquivalent, sp36Equivalent, kclEquivalent);

            // Rekomendasi berdasarkan tanaman, lokasi, dan jenis tanah
            Serial.println("Proses rekomendasi...");
            rek = recommendation(
                ureaEquivalent,
                sp36Equivalent,
                kclEquivalent,
                cropSelection,
                locSelection,
                andisolSelection
            );

            Serial.println("Rekomendasi selesai");
            Serial.printf("Rekomendasi Urea : %u g/m2\n", rek.urea);
            Serial.printf("Rekomendasi SP36 : %u g/m2\n", rek.sp36);
            Serial.printf("Rekomendasi KCl  : %u g/m2\n", rek.kcl);

            Serial.println("Nilai optimal NPK:");
            Serial.println(rek.n);
            Serial.println(rek.p);
            Serial.println(rek.k);

            // Kirim Data ke aplikasi
            String dataToSend =
                "done," +
                String(rek.urea) + "," +
                String(rek.sp36) + "," +
                String(rek.kcl) + "," +
                rek.n + "," +
                rek.p + "," +
                rek.k + "," +
                String(rek.status);

            Serial.println("Data dikirim ke aplikasi:");
            Serial.println(dataToSend);

            if (isConnected) {
                Serial.println("Kirim");
                BlueSerial.print(dataToSend);
            }

            Serial.printf(
                "Selesai\nWaktu pemrosesan rekomendasi : %lu ms\n",
                millis() - timeRun
            );

            Serial.println("Kelar");

            // Wajib reset agar rekomendasi berikutnya tidak membawa data lama
            resetRecommendationBuffer();

            mode = 1;
            sensorState = 0;
            lastTime1 = millis();
        }
    }
}