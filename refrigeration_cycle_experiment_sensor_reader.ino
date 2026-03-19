#include <Wire.h>
#include <Adafruit_ADS1X15.h>
#include <math.h>

Adafruit_ADS1115 ads;

bool running          = false;
bool adsAvailable     = false;
unsigned long startTime        = 0;
unsigned long lastSendTime     = 0;
unsigned long lastHealthCheck  = 0;

const unsigned long SEND_INTERVAL         = 300;
const unsigned long HEALTH_CHECK_INTERVAL = 5000;
bool DEBUG_VOLTAGES = true;
bool SEND_DATA      = true;

const int MAX_FAULTS = 20;
bool     activeFaults[MAX_FAULTS + 1];
unsigned long faultTimestamps[MAX_FAULTS + 1];
int faultCount = 0;

double lastADC[4]    = {-9999, -9999, -9999, -9999};
int    frozenCount[4] = {0, 0, 0, 0};
const int FROZEN_THRESHOLD = 20;

double condenserTemp = 0;
double waterTemp     = 0;
double evapTemp      = 0;
double evapPressure  = 0;

double lastV0 = 0;
double lastV1 = 0;
double lastV2 = 0;
double lastV3 = 0;

const float ADC_MULTIPLIER = 0.1875;
const double V_SUPPLY = 5.04;

const double NTC_R_SERIES    = 9810.0;
const double NTC_R_NOMINAL   = 10000.0;
const double NTC_T_NOMINAL   = 25.0;
const double NTC_B_COEFF     = 3435.0;

const double PT_R_SERIES = 981.0;

const int AKS11_SIZE = 86;
const PROGMEM uint16_t AKS11_OHM[] = {
   803, 807, 811, 815, 819, 823, 827, 831, 835, 839,
   843, 847, 851, 855, 859, 862, 866, 870, 874, 878,
   882, 886, 890, 894, 898, 902, 906, 910, 914, 918,
   922, 926, 929, 933, 937, 941, 945, 949, 953, 957,
   961, 965, 969, 973, 977, 980, 984, 988, 992, 996,
  1000,1004,1008,1011,1015,1019,1023,1027,1031,1035,
  1039,1043,1047,1050,1054,1058,1062,1066,1068,1070,
  1074,1082,1086,1090,1094,1097,1101,1105,1109,1113,
  1117,1121,1124,1128,1132,1136
};
const int AKS11_T_START = -50;

const double KELLER_V_MIN    = 0.5;
const double KELLER_V_MAX    = 4.5;
const double KELLER_P_MIN    = 0.0;
const double KELLER_P_MAX    = 10.0;

double adcToVoltage(int16_t adcValue) {
  return adcValue * ADC_MULTIPLIER / 1000.0;
}

double voltageToTempNTC(double voltage) {
  if (voltage <= 0.01 || voltage >= V_SUPPLY - 0.01) return -999.0;
  double resistance = NTC_R_SERIES * voltage / (V_SUPPLY - voltage);
  if (resistance <= 0) return -999.0;
  double steinhart = log(resistance / NTC_R_NOMINAL) / NTC_B_COEFF;
  steinhart += 1.0 / (NTC_T_NOMINAL + 273.15);
  return (1.0 / steinhart) - 273.15;
}

double voltageToTempAKS11(double voltage) {
  if (voltage <= 0.01 || voltage >= V_SUPPLY - 0.01) return -999.0;
  double R = PT_R_SERIES * voltage / (V_SUPPLY - voltage);

  uint16_t r_first = pgm_read_word(&AKS11_OHM[0]);
  uint16_t r_last  = pgm_read_word(&AKS11_OHM[AKS11_SIZE - 1]);
  if (R < r_first || R > r_last) return -999.0;

  for (int i = 0; i < AKS11_SIZE - 1; i++) {
    uint16_t r_lo = pgm_read_word(&AKS11_OHM[i]);
    uint16_t r_hi = pgm_read_word(&AKS11_OHM[i + 1]);
    if (R >= r_lo && R <= r_hi) {
      double frac = (R - r_lo) / (double)(r_hi - r_lo);
      return (AKS11_T_START + i) + frac;
    }
  }
  return -999.0;
}

double voltageToKellerPressure(double voltage) {
  if (voltage < KELLER_V_MIN - 0.2) return -1.0;
  if (voltage > KELLER_V_MAX + 0.2) return -1.0;
  double ratio = (voltage - KELLER_V_MIN) / (KELLER_V_MAX - KELLER_V_MIN);
  double pressure = KELLER_P_MIN + ratio * (KELLER_P_MAX - KELLER_P_MIN);
  if (pressure < -0.5) pressure = -0.5;
  if (pressure > KELLER_P_MAX + 1.0) pressure = KELLER_P_MAX + 1.0;
  return pressure;
}

void initFaults() {
  for (int i = 0; i <= MAX_FAULTS; i++) {
    activeFaults[i]    = false;
    faultTimestamps[i] = 0;
  }
  faultCount = 0;
}

void setFault(int code, const char* message) {
  if (code < 1 || code > MAX_FAULTS) return;
  if (!activeFaults[code]) {
    activeFaults[code]    = true;
    faultTimestamps[code] = millis();
    faultCount++;
    Serial.print("FAULT:E");
    if (code < 10)       Serial.print("00");
    else if (code < 100) Serial.print("0");
    Serial.print(code);
    Serial.print(":");
    Serial.println(message);
  }
}

void clearFault(int code) {
  if (code < 1 || code > MAX_FAULTS) return;
  if (activeFaults[code]) {
    activeFaults[code] = false;
    faultCount--;
  }
}

void clearAllFaults() {
  initFaults();
  Serial.println("FAULTS_CLEARED");
}

void printActiveFaults() {
  if (faultCount == 0) {
    Serial.println("NO_FAULTS");
    return;
  }
  Serial.print("ACTIVE_FAULTS:");
  Serial.println(faultCount);
  for (int i = 1; i <= MAX_FAULTS; i++) {
    if (activeFaults[i]) {
      Serial.print("  E");
      if (i < 10)       Serial.print("00");
      else if (i < 100) Serial.print("0");
      Serial.print(i);
      Serial.print(" (");
      Serial.print((millis() - faultTimestamps[i]) / 1000);
      Serial.println("s ago)");
    }
  }
}

void checkI2CBus() {
  Wire.beginTransmission(0x48);
  byte error = Wire.endTransmission();
  if (error == 0) {
    clearFault(2);
    if (!adsAvailable) {
      adsAvailable = true;
      ads.begin();
      clearFault(1);
    }
  } else if (error == 2) {
    setFault(1, "ADS1115 bulunamadi");
    adsAvailable = false;
  } else if (error == 4) {
    setFault(2, "I2C iletisim hatasi");
  } else {
    setFault(15, "I2C bus mesgul/timeout");
  }
}

void checkSensorValues() {
  if (condenserTemp < -50 || condenserTemp > 150 || condenserTemp == -999.0) {
    setFault(3, "Kondenser sicaklik sensoru arizasi");
  } else {
    clearFault(3);
  }
  if (condenserTemp > 70 && condenserTemp != -999.0) {
    setFault(12, "Kondenser asiri sicaklik >70C");
  } else {
    clearFault(12);
  }
  if ((condenserTemp < -10 || condenserTemp > 80) && condenserTemp != -999.0) {
    setFault(7, "Kondenser sicaklik aralik disi");
  } else {
    clearFault(7);
  }

  if (waterTemp < -50 || waterTemp > 150 || waterTemp == -999.0) {
    setFault(4, "Sogutma suyu sicaklik sensoru arizasi");
  } else {
    clearFault(4);
  }
  if ((waterTemp < -10 || waterTemp > 60) && waterTemp != -999.0) {
    setFault(8, "Sogutma suyu sicaklik aralik disi");
  } else {
    clearFault(8);
  }

  if (evapTemp < -80 || evapTemp > 100 || evapTemp == -999.0) {
    setFault(5, "Evaporator sicaklik sensoru arizasi");
  } else {
    clearFault(5);
  }
  if (evapTemp < -40 && evapTemp != -999.0) {
    setFault(13, "Evaporator asiri soguk <-40C");
  } else {
    clearFault(13);
  }
  if ((evapTemp < -30 || evapTemp > 40) && evapTemp != -999.0) {
    setFault(9, "Evaporator sicaklik aralik disi");
  } else {
    clearFault(9);
  }

  if (evapPressure < -0.5 || evapPressure > 12) {
    setFault(6, "Basinc sensoru arizasi");
  } else {
    clearFault(6);
  }
  if (evapPressure > 10) {
    setFault(14, "Basinc asiri yuksek >10 bar");
  } else {
    clearFault(14);
  }
  if (evapPressure > 8) {
    setFault(10, "Basinc aralik disi >8 bar");
  } else {
    clearFault(10);
  }
  if (evapPressure >= 0 && evapPressure < 1.0) {
    setFault(11, "Basinc aralik disi <1.0 bar");
  } else {
    clearFault(11);
  }

  if (running && (millis() - startTime) > 7200000UL) {
    setFault(19, "Kompresor asiri calisma suresi >2h");
  } else {
    clearFault(19);
  }

  if (Serial.availableForWrite() < 10) {
    setFault(16, "Serial buffer tasmasi");
  } else {
    clearFault(16);
  }
}

void checkSensorFrozen(int channel, double value) {
  if (channel < 0 || channel > 3) return;
  if (abs(value - lastADC[channel]) < 0.001) {
    frozenCount[channel]++;
    if (frozenCount[channel] >= FROZEN_THRESHOLD) {
      setFault(18, "ADC degeri donmus (frozen)");
    }
  } else {
    frozenCount[channel] = 0;
    bool anyFrozen = false;
    for (int i = 0; i < 4; i++) {
      if (frozenCount[i] >= FROZEN_THRESHOLD) anyFrozen = true;
    }
    if (!anyFrozen) clearFault(18);
  }
  lastADC[channel] = value;
}

void runHealthCheck() {
  checkI2CBus();
  checkSensorValues();
  checkSensorFrozen(0, condenserTemp);
  checkSensorFrozen(1, waterTemp);
  checkSensorFrozen(2, evapTemp);
  checkSensorFrozen(3, evapPressure);
}

void readSensors() {
  if (!adsAvailable) return;

  int16_t adc0 = ads.readADC_SingleEnded(0);
  int16_t adc1 = ads.readADC_SingleEnded(1);
  int16_t adc2 = ads.readADC_SingleEnded(2);
  int16_t adc3 = ads.readADC_SingleEnded(3);

  double v0 = adcToVoltage(adc0);
  double v1 = adcToVoltage(adc1);
  double v2 = adcToVoltage(adc2);
  double v3 = adcToVoltage(adc3);

  lastV0 = v0;
  lastV1 = v1;
  lastV2 = v2;
  lastV3 = v3;

  condenserTemp = voltageToTempNTC(v0);
  waterTemp     = voltageToTempNTC(v1);
  evapTemp      = voltageToTempAKS11(v2);
  evapPressure  = voltageToKellerPressure(v3);
}

void printVoltages() {
  Serial.print("V: A0=");
  Serial.print(lastV0, 4);
  Serial.print("V  A1=");
  Serial.print(lastV1, 4);
  Serial.print("V  A2=");
  Serial.print(lastV2, 4);
  Serial.print("V  A3=");
  Serial.print(lastV3, 4);
  Serial.println("V");
}

void printStatus() {
  Serial.println("--- STATUS ---");
  Serial.print("ADS1115:");
  Serial.println(adsAvailable ? "OK" : "NOT_FOUND");
  Serial.print("RUNNING:");
  Serial.println(running ? "YES" : "NO");
  if (running) {
    Serial.print("UPTIME:");
    unsigned long sec = (millis() - startTime) / 1000;
    Serial.print(sec / 60);
    Serial.print("m ");
    Serial.print(sec % 60);
    Serial.println("s");
  }
  Serial.print("FAULTS:");
  Serial.println(faultCount);
  Serial.print("FREE_RAM:");
  Serial.println(freeRam());
  Serial.println("--------------");
}

int freeRam() {
  extern int __heap_start, *__brkval;
  int v;
  return (int)&v - (__brkval == 0 ? (int)&__heap_start : (int)__brkval);
}

void setup() {
  Serial.begin(9600);
  Wire.begin();
  initFaults();

  Wire.beginTransmission(0x48);
  byte error = Wire.endTransmission();
  if (error == 0) {
    ads.begin();
    adsAvailable = true;
  } else {
    adsAvailable = false;
    setFault(1, "ADS1115 bulunamadi");
  }

  delay(200);
  Serial.println("HANDSHAKE:RCE_DEVICE_V1");
}

void loop() {
  if (Serial.available()) {
    String cmd = Serial.readStringUntil('\n');
    cmd.trim();
    String upper = cmd;
    upper.toUpperCase();

    if (upper == "START" && !running) {
      running   = true;
      startTime = millis();
      Serial.println("STARTED");
    }
    else if (upper == "STOP" && running) {
      running = false;
      Serial.println("STOPPED");
    }
    else if (upper == "STATUS") {
      printStatus();
    }
    else if (upper == "FAULTS") {
      printActiveFaults();
    }
    else if (upper == "CLEAR") {
      clearAllFaults();
    }
    else if (upper == "PING") {
      Serial.println("HANDSHAKE:RCE_DEVICE_V1");
    }
  }

  unsigned long now = millis();

  if (now - lastHealthCheck >= HEALTH_CHECK_INTERVAL) {
    lastHealthCheck = now;
    runHealthCheck();
  }

  if (!running) return;

  readSensors();

  if (now - lastSendTime >= SEND_INTERVAL) {
    lastSendTime = now;
    if (SEND_DATA) {
      Serial.print(condenserTemp, 2);
      Serial.print(",");
      Serial.print(waterTemp, 2);
      Serial.print(",");
      Serial.print(evapTemp, 2);
      Serial.print(",");
      Serial.println(evapPressure, 2);
    }
    if (DEBUG_VOLTAGES) printVoltages();
  }
}
