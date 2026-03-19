# Soğutma Çevrimi Deney Sistemi — Arduino Firmware

## Genel Bakış

Bu firmware, soğutma çevrimi deney setindeki 4 sensörü ADS1115 16-bit ADC üzerinden okur, seri port üzerinden bilgisayara iletir. Flutter masaüstü uygulaması ile birlikte çalışır.

## Donanım

### Mikrodenetleyici
- Arduino Uno veya Nano
- USB üzerinden bilgisayara bağlı (Serial 9600 baud)

### ADC Modülü
- ADS1115 16-bit, 4 kanallı, I2C
- I2C adresi: 0x48 (ADDR → GND)
- Çözünürlük: 0.1875 mV/bit (varsayılan gain)

### Kablo Bağlantıları

```
ADS1115          Arduino Uno/Nano
────────         ────────────────
VDD         →    5V
GND         →    GND
SDA         →    A4
SCL         →    A5
ADDR        →    GND
```

## Sensörler

### A0 — Kondenser Sıcaklık
- **Sensör:** 10K NTC termistör
- **Devre:** Gerilim bölücü, 9810Ω seri direnç, +5V tarafında
- **Şema:** `+5V ── [9810Ω] ──┬── [NTC 10K] ── GND` / `A0 ←─────────────┘`
- **Dönüşüm:** Steinhart-Hart B-parametre denklemi
- **Parametreler:** R0=10000Ω, T0=25°C, B=3435
- **Formül:** `R = 9810 × V / (5.04 - V)` sonra `1/T = 1/298.15 + (1/3435) × ln(R/10000)`
- **Çalışma aralığı:** -10°C ile +80°C

### A1 — Soğutma Suyu Sıcaklık
- **Sensör:** 10K NTC termistör (A0 ile aynı tip)
- **Devre:** Gerilim bölücü, 9810Ω seri direnç, +5V tarafında
- **Şema:** `+5V ── [9810Ω] ──┬── [NTC 10K] ── GND` / `A1 ←─────────────┘`
- **Dönüşüm:** Steinhart-Hart B-parametre denklemi (A0 ile aynı)
- **Çalışma aralığı:** -10°C ile +60°C

### A2 — Evaporatör Sıcaklık
- **Sensör:** Danfoss AKS 11 (PT1000, ~4 ohm/°C)
- **Devre:** Gerilim bölücü, 981Ω seri direnç, +5V tarafında
- **Şema:** `+5V ── [981Ω] ──┬── [PT1000] ── GND` / `A2 ←────────────┘`
- **Dönüşüm:** Danfoss datasheet'inden 86 noktalı lookup table + lineer interpolasyon
- **Tablo aralığı:** -50°C (803Ω) ile +35°C (1136Ω)
- **Formül:** `R = 981 × V / (5.04 - V)` sonra tabloda iki komşu direnç arasında interpolasyon
- **Hassasiyet:** Tablo noktalarında 0°C hata, arası lineer interpolasyon

### A3 — Evaporatör Basınç
- **Sensör:** Keller 21C piezorezistif basınç transmitteri
- **Çıkış:** 0.5V – 4.5V ratiometric (5V besleme)
- **Aralık:** 0 – 10 bar
- **Bağlantı:** +Vs → 5V, GND → GND, +OUT → A3
- **Formül:** `P = (V - 0.5) / (4.5 - 0.5) × 10.0 bar`
- **Doğruluk:** ±0.25% FS (oda sıcaklığında)

## Seri Haberleşme

### Veri Formatı
```
condenserTemp,waterTemp,evapTemp,evapPressure
48.31,35.72,-5.45,5.80
```
- Sıcaklıklar: °C, 2 ondalık
- Basınç: bar, 2 ondalık
- Gönderim aralığı: 300ms
- Sensör arızasında ilgili değer `-999.00` döner

### Komutlar (bilgisayardan Arduino'ya)

| Komut  | Açıklama                        | Yanıt             |
|--------|----------------------------------|--------------------|
| START  | Veri göndermeye başla            | STARTED            |
| STOP   | Veri göndermeyi durdur           | STOPPED            |
| STATUS | Sistem durumu raporu             | Çok satırlı rapor  |
| FAULTS | Aktif arızaları listele          | Arıza listesi      |
| CLEAR  | Arıza geçmişini temizle          | FAULTS_CLEARED     |
| PING   | Handshake / cihaz doğrulama      | HANDSHAKE:RCE_DEVICE_V1 |

### Handshake
Arduino açılışta otomatik olarak `HANDSHAKE:RCE_DEVICE_V1` gönderir. Flutter uygulaması bu mesajı bekler ve doğru cihaza bağlandığını anlar. `PING` komutu ile tekrar istenebilir.

## Arıza Sistemi

### Arıza Mesaj Formatı
```
FAULT:EXXX:açıklama
```
Örnek: `FAULT:E001:ADS1115 bulunamadi`

### Arıza Kodları

| Kod  | Açıklama                          | Seviye  |
|------|-----------------------------------|---------|
| E001 | ADS1115 ADC bulunamadı            | KRİTİK  |
| E002 | ADS1115 I2C iletişim hatası       | KRİTİK  |
| E003 | Kondenser sıcaklık sensörü arızası| HATA    |
| E004 | Soğutma suyu sıcaklık sensörü     | HATA    |
| E005 | Evaporatör sıcaklık sensörü       | HATA    |
| E006 | Basınç sensörü arızası            | HATA    |
| E007 | Kondenser sıcaklık aralık dışı    | UYARI   |
| E008 | Soğutma suyu sıcaklık aralık dışı | UYARI   |
| E009 | Evaporatör sıcaklık aralık dışı   | UYARI   |
| E010 | Basınç aralık dışı (>8 bar)       | UYARI   |
| E011 | Basınç aralık dışı (<1.0 bar)     | UYARI   |
| E012 | Kondenser aşırı sıcaklık (>70°C)  | TEHLİKE |
| E013 | Evaporatör aşırı soğuk (<-40°C)   | TEHLİKE |
| E014 | Basınç aşırı yüksek (>10 bar)     | TEHLİKE |
| E015 | I2C bus meşgul / timeout          | KRİTİK  |
| E016 | Serial buffer taşması             | UYARI   |
| E017 | Sensör okuma timeout              | HATA    |
| E018 | ADC değeri donmuş (frozen)        | HATA    |
| E019 | Kompresör aşırı çalışma (>2h)     | UYARI   |
| E020 | Sistem watchdog reset             | KRİTİK  |

### Arıza Tespiti Nasıl Çalışır

**Sensör arızası (E003-E006):** Hesaplanan değer fiziksel olarak imkansız aralıktaysa veya -999 dönüyorsa tetiklenir.

**Aralık dışı (E007-E011):** Değer normal çalışma aralığının dışındaysa tetiklenir. Sensör çalışıyor ama değer beklenmedik.

**Tehlike (E012-E014):** Sistem güvenliği açısından kritik eşik aşıldığında tetiklenir.

**ADC donmuş (E018):** Bir sensörün ADC değeri ardışık 20 okumada 0.001'den az değişirse tetiklenir. Sensör kopmuş veya kablo sorunlu olabilir. `FROZEN_THRESHOLD` sabiti ile ayarlanır.

**I2C kontrol (E001, E002, E015):** Her 5 saniyede ADS1115'e I2C ping atılır. Cevap gelmezse veya hata dönerse tetiklenir.

## Debug Modları

Kodun başında iki flag var:

```cpp
bool DEBUG_VOLTAGES = true;   // voltaj debug satırı
bool SEND_DATA      = true;   // veri satırı
```

### Kombinasyonlar

| DEBUG_VOLTAGES | SEND_DATA | Çıktı                                                |
|----------------|-----------|-------------------------------------------------------|
| false          | true      | `48.31,35.72,-5.45,5.80` (normal çalışma)            |
| true           | true      | Veri satırı + `V: A0=2.53V A1=2.69V A2=0.54V A3=0.54V` |
| true           | false     | Sadece voltaj satırı (kalibrasyon için)               |
| false          | false     | Hiçbir periyodik çıktı yok (sadece komut yanıtları)   |

### Voltaj Satırı Formatı
```
V: A0=2.5316V  A1=2.6976V  A2=0.5490V  A3=0.5439V
```
Flutter uygulaması `V:` ile başlayan satırları yok sayar, bu yüzden debug açıkken bile uygulama bozulmaz.

## Kalibrasyon

### NTC Kalibrasyonu
1. `DEBUG_VOLTAGES = true`, `SEND_DATA = true` yap
2. Referans termometre ile oda sıcaklığını ölç
3. Serial Monitor'den okunan sıcaklığı karşılaştır
4. Fark varsa `NTC_B_COEFF` değerini ayarla (yukarı = daha düşük okuma)
5. `V_SUPPLY` değerini multimetre ile doğrula

### PT1000 (AKS 11) Kalibrasyonu
Danfoss datasheet tablosu kullanılıyor, kalibrasyon gerekmez. Seri direnci (981Ω) multimetre ile doğrula.

### Basınç Kalibrasyonu
Keller 21C fabrika kalibreli. 0 bar'da 0.5V, 10 bar'da 4.5V okuması beklenir. `V_SUPPLY` doğru olmalı (sensör 5V ile besleniyor).

## Sabitler Özeti

| Sabit             | Değer   | Açıklama                                |
|-------------------|---------|-----------------------------------------|
| SEND_INTERVAL     | 300 ms  | Veri gönderme periyodu                  |
| HEALTH_CHECK_INTERVAL | 5000 ms | Sağlık kontrolü periyodu           |
| FROZEN_THRESHOLD  | 20      | Donmuş sensör tespiti eşiği (okuma sayısı) |
| V_SUPPLY          | 5.04 V  | Arduino 5V pin gerçek voltajı           |
| NTC_R_SERIES      | 9810 Ω  | NTC gerilim bölücü seri direnci         |
| NTC_R_NOMINAL     | 10000 Ω | NTC 25°C nominal direnci                |
| NTC_B_COEFF       | 3435    | NTC B katsayısı                         |
| PT_R_SERIES       | 981 Ω   | PT1000 gerilim bölücü seri direnci      |
| ADC_MULTIPLIER    | 0.1875  | ADS1115 mV/bit (gain 2/3)              |
| KELLER_V_MIN      | 0.5 V   | 0 bar karşılığı voltaj                  |
| KELLER_V_MAX      | 4.5 V   | 10 bar karşılığı voltaj                 |

## Bağımlılıklar

Arduino IDE kütüphaneleri:
- `Wire.h` (dahili)
- `Adafruit_ADS1X15` (Library Manager'dan yükle)
- `math.h` (dahili)

## Tipik Çalışma Değerleri (R-407C)

| Parametre              | Aralık          |
|------------------------|-----------------|
| Evaporatör basıncı     | 4.5 – 6.5 bar   |
| Kondenser sıcaklığı    | 45 – 55 °C      |
| Soğutma suyu           | 28 – 36 °C      |
| Evaporatör sıcaklığı   | -10 – 0 °C      |
| Kızgınlık (superheat)  | 3 – 8 °C        |
