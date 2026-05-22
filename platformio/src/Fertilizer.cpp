#include <Arduino.h>
#include <math.h>
#include "Fertilizer.h"

float DEPTH = 15;
float DENSITY = 1.3;

/*
Memberikan hasil rekomendasi pupuk dari pembacaan NPK.

Crop:
0 = Cabai Merah
1 = Bawang Merah
2 = Bawang Putih
3 = Kubis
4 = Kentang

Location:
0 = Kab Bandung
1 = Kab Bandung Barat

isAndisol:
0 = Non Andisol
1 = Andisol

Input fungsi:
urea, sp36, kcl masih dalam satuan kg/ha.
Dataset FERTILIZER juga dalam satuan kg/ha.

Output rekomendasi:
hasil.urea, hasil.sp36, hasil.kcl dikonversi menjadi g/m2
agar sesuai dengan satuan yang ditampilkan pada aplikasi.
*/
Recomendation recommendation(float urea, float sp36, float kcl, uint8_t crop, uint8_t loc, uint8_t isAndisol) {
    Recomendation hasil;

    uint16_t minUrea, minSP36, minKCl;
    uint16_t maxUrea, maxSP36, maxKCl;

    Serial.println("=== INPUT REKOMENDASI ===");
    Serial.printf("Urea ekuivalen  : %.2f kg/ha\n", urea);
    Serial.printf("SP36 ekuivalen  : %.2f kg/ha\n", sp36);
    Serial.printf("KCl ekuivalen   : %.2f kg/ha\n", kcl);
    Serial.printf("Crop            : %u\n", crop);
    Serial.printf("Location        : %u\n", loc);
    Serial.printf("Andisol         : %u\n", isAndisol);
    Serial.printf("DEPTH           : %.2f cm\n", DEPTH);
    Serial.printf("DENSITY         : %.2f g/cm3\n", DENSITY);

    // =========================
    // Load dataset kg/ha
    // =========================
    minUrea = FERTILIZER[loc][isAndisol][0][crop][0];
    maxUrea = FERTILIZER[loc][isAndisol][1][crop][0];

    minSP36 = FERTILIZER[loc][isAndisol][0][crop][1];
    maxSP36 = FERTILIZER[loc][isAndisol][1][crop][1];

    minKCl = FERTILIZER[loc][isAndisol][0][crop][2];
    maxKCl = FERTILIZER[loc][isAndisol][1][crop][2];

    Serial.println("=== DATASET kg/ha ===");
    Serial.printf("Dataset Urea Min : %u, Max : %u\n", minUrea, maxUrea);
    Serial.printf("Dataset SP36 Min : %u, Max : %u\n", minSP36, maxSP36);
    Serial.printf("Dataset KCl  Min : %u, Max : %u\n", minKCl, maxKCl);

    // =========================
    // Target rekomendasi
    // Menggunakan nilai tengah dataset
    // =========================
    float targetUreaKgHa = (float(minUrea) + float(maxUrea)) / 2.0;
    float targetSP36KgHa = (float(minSP36) + float(maxSP36)) / 2.0;
    float targetKClKgHa  = (float(minKCl)  + float(maxKCl))  / 2.0;

    Serial.println("=== TARGET NILAI TENGAH DATASET kg/ha ===");
    Serial.printf("Target Urea : %.2f kg/ha\n", targetUreaKgHa);
    Serial.printf("Target SP36 : %.2f kg/ha\n", targetSP36KgHa);
    Serial.printf("Target KCl  : %.2f kg/ha\n", targetKClKgHa);

    // =========================
    // Hitung rekomendasi kg/ha
    // =========================
    float rekomUreaKgHa = 0;
    float rekomSP36KgHa = 0;
    float rekomKClKgHa  = 0;

    if (urea < minUrea) {
        rekomUreaKgHa = targetUreaKgHa - urea;
    }

    if (sp36 < minSP36) {
        rekomSP36KgHa = targetSP36KgHa - sp36;
    }

    if (kcl < minKCl) {
        rekomKClKgHa = targetKClKgHa - kcl;
    }

    Serial.println("=== REKOMENDASI kg/ha ===");
    Serial.printf("Rekomendasi Urea : %.2f kg/ha\n", rekomUreaKgHa);
    Serial.printf("Rekomendasi SP36 : %.2f kg/ha\n", rekomSP36KgHa);
    Serial.printf("Rekomendasi KCl  : %.2f kg/ha\n", rekomKClKgHa);

    // =========================
    // Konversi kg/ha ke g/m2
    // 1 kg/ha = 0.1 g/m2
    // Maka kg/ha dibagi 10
    // =========================
    hasil.urea = (uint16_t)round(rekomUreaKgHa / 10.0);
    hasil.sp36 = (uint16_t)round(rekomSP36KgHa / 10.0);
    hasil.kcl  = (uint16_t)round(rekomKClKgHa / 10.0);

    Serial.println("=== REKOMENDASI g/m2 UNTUK APLIKASI ===");
    Serial.printf("Rekomendasi Urea : %u g/m2\n", hasil.urea);
    Serial.printf("Rekomendasi SP36 : %u g/m2\n", hasil.sp36);
    Serial.printf("Rekomendasi KCl  : %u g/m2\n", hasil.kcl);

    // =========================
    // Status
    // 0 = Perlu Pemupukan
    // 1 = Optimal
    // 2 = Berlebih / Butuh Pencucian
    // =========================
    if (urea < minUrea || sp36 < minSP36 || kcl < minKCl) {
        hasil.status = 0;
    }
    else if (
        urea >= minUrea && urea <= maxUrea &&
        sp36 >= minSP36 && sp36 <= maxSP36 &&
        kcl >= minKCl && kcl <= maxKCl
    ) {
        hasil.status = 1;
    }
    else if (urea > maxUrea || sp36 > maxSP36 || kcl > maxKCl) {
        hasil.status = 2;
    }
    else {
        hasil.status = 0;
    }

    Serial.printf("Status : %u\n", hasil.status);

    // =========================
    // Nilai optimal NPK dalam mg/kg
    // Untuk ditampilkan di aplikasi
    // =========================
    hasil.n =
        String(int(doseToPpm(fertilizerToDose(1, float(minUrea))))) + "-" +
        String(int(doseToPpm(fertilizerToDose(1, float(maxUrea)))));

    hasil.p =
        String(int(doseToPpm(fertilizerToDose(2, float(minSP36))))) + "-" +
        String(int(doseToPpm(fertilizerToDose(2, float(maxSP36)))));

    hasil.k =
        String(int(doseToPpm(fertilizerToDose(3, float(minKCl))))) + "-" +
        String(int(doseToPpm(fertilizerToDose(3, float(maxKCl)))));

    Serial.println("=== NILAI OPTIMAL NPK mg/kg ===");
    Serial.printf("Optimal N : %s mg/kg\n", hasil.n.c_str());
    Serial.printf("Optimal P : %s mg/kg\n", hasil.p.c_str());
    Serial.printf("Optimal K : %s mg/kg\n", hasil.k.c_str());

    return hasil;
}

/*
Perubahan konsentrasi sensor dari mg/kg menjadi kadar unsur kg/ha.

Rumus:
kg/ha = (mg/kg x BD x LD) / 10

BD = massa jenis tanah
LD = kedalaman tanah
*/
float ppmToDose(float value) {
    return (value * DENSITY * DEPTH) / 10.0;
}

/*
Perubahan kadar unsur kg/ha menjadi konsentrasi mg/kg.

Rumus:
mg/kg = (kg/ha x 10) / (BD x LD)
*/
float doseToPpm(float value) {
    return (value * 10.0) / (DENSITY * DEPTH);
}

/*
Perubahan kadar unsur kg/ha menjadi dosis pupuk kg/ha.

type:
1 = N ke Urea
2 = P ke SP-36
3 = K ke KCl
*/
float doseToFertilizer(uint8_t type, float value) {
    switch (type) {
        case 1: // N ke Urea, Urea mengandung 46% N
            return (value / 46.0) * 100.0;

        case 2: // P ke SP36, SP-36 mengandung 15.696% P
            return (value / 15.696) * 100.0;

        case 3: // K ke KCl, KCl mengandung 49.8% K
            return (value / 49.8) * 100.0;

        default:
            return 0;
    }
}

/*
Perubahan dosis pupuk kg/ha menjadi kadar unsur kg/ha.

type:
1 = Urea ke N
2 = SP-36 ke P
3 = KCl ke K
*/
float fertilizerToDose(uint8_t type, float value) {
    switch (type) {
        case 1: // Urea ke N
            return value * 46.0 / 100.0;

        case 2: // SP36 ke P
            return value * 15.696 / 100.0;

        case 3: // KCl ke K
            return value * 49.8 / 100.0;

        default:
            return 0;
    }
}