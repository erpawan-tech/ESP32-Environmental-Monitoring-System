/*
  =====================================================================
                    ESP32 ENVIRONMENT MONITOR
  =====================================================================

   Sensors:
   - MQ-7       : CO
   - MH-Z19B    : CO2
   - PMS7003    : PM1.0, PM2.5, PM10
   - 0x40 I2C   : Temperature + Humidity

   Features:
   - Sensor readings every 2 seconds
   - Live serial output every 1 minute
   - LittleFS CSV logging every 1 minute
   - PM1.0 + PM2.5 + PM10
   - CO + CO2
   - Temperature + Humidity
   - MQ-7 R0 calibration
   - R0 stored in ESP32 Preferences
   - I2C sensor detection
   - I2C sensor reset
   - Date / Day / Time
   - Serial commands

   SERIAL COMMANDS:
   -----------------
   SET_TIME YYYY-MM-DD HH:MM:SS
   TS <UNIX_TIMESTAMP>

   CALIBRATE_R0

   CSV_STATUS
   CSV_DUMP
   CSV_CLEAR

  =====================================================================
*/

#include <Wire.h>
#include <esp_system.h>
#include <math.h>
#include <FS.h>
#include <LittleFS.h>
#include <Preferences.h>
#include <time.h>
#include <sys/time.h>


// =====================================================================
// GLOBAL OBJECTS
// =====================================================================

Preferences prefs;


// =====================================================================
// PIN CONFIGURATION
// =====================================================================

// ---------------------------------------------------------------------
// MQ-7
// ---------------------------------------------------------------------

#define MQ7_PIN 34


// ---------------------------------------------------------------------
// MH-Z19B
// ---------------------------------------------------------------------

#define MHZ_RX 26
#define MHZ_TX 27

HardwareSerial mhzSerial(2);


// ---------------------------------------------------------------------
// PMS7003
// ---------------------------------------------------------------------

#define PMS_RX 18
#define PMS_TX 19

HardwareSerial pmsSerial(1);


// ---------------------------------------------------------------------
// I2C
// ---------------------------------------------------------------------

#define I2C_SDA 21
#define I2C_SCL 22


// ---------------------------------------------------------------------
// Temperature / Humidity sensor
//
// Your working test code uses address 0x40.
// Commands:
//   0xF3 = Temperature
//   0xF5 = Humidity
// ---------------------------------------------------------------------

#define TEMP_HUM_SENSOR_ADDR 0x40


// =====================================================================
// MQ-7 CONFIGURATION
// =====================================================================

const float MQ7_DIVIDER_TOP_OHMS    = 1000.0f;
const float MQ7_DIVIDER_BOTTOM_OHMS = 2000.0f;

const float MQ7_VC      = 5.0f;
const float MQ7_RL_OHMS = 10000.0f;

const float MQ7_DEFAULT_R0 = 4500.0f;


// ---------------------------------------------------------------------
// MQ-7 CO curve
// ---------------------------------------------------------------------

const float MQ7_CO_CURVE_A = 100.0f;
const float MQ7_CO_CURVE_B = -1.60f;


// ---------------------------------------------------------------------
// ADC sampling
// ---------------------------------------------------------------------

const int MQ7_SAMPLES = 16;


// ---------------------------------------------------------------------
// Current R0
// ---------------------------------------------------------------------

float mq7_R0 = 0.0f;


// =====================================================================
// SENSOR TIMING
// =====================================================================

// ---------------------------------------------------------------------
// All sensors are refreshed every 2 seconds.
// ---------------------------------------------------------------------

const unsigned long SENSOR_READ_INTERVAL_MS = 2000;


// ---------------------------------------------------------------------
// Live serial output every 1 minute.
// ---------------------------------------------------------------------

const unsigned long PRINT_INTERVAL_MS = 60000;


// ---------------------------------------------------------------------
// Internal LittleFS CSV logging every 1 minute.
// ---------------------------------------------------------------------

const unsigned long CSV_INTERVAL_MS = 60000;


// ---------------------------------------------------------------------
// Timers
// ---------------------------------------------------------------------

unsigned long lastSensorRead = 0;
unsigned long lastPrint      = 0;
unsigned long lastCsvWrite   = 0;


// =====================================================================
// CSV CONFIGURATION
// =====================================================================

const char *CSV_FILE = "/environment.csv";

uint32_t csvRowsSaved = 0;

bool csvReady = false;


// =====================================================================
// SENSOR DATA STRUCTURES
// =====================================================================

// =====================================================================
// MQ-7 DATA
// =====================================================================

struct MQ7Data {

  int raw = 0;

  float adcVoltage = 0.0f;

  float sensorVoltage = 0.0f;

  float rs = NAN;

  float ratio = NAN;

  float ppm = NAN;

  bool valid = false;

  bool ppmValid = false;
};


// =====================================================================
// MH-Z19B DATA
// =====================================================================

struct MHZData {

  uint16_t co2 = 0;

  int8_t temperature = 0;

  bool valid = false;
};


// =====================================================================
// PMS7003 DATA
// =====================================================================

struct PMSData {

  uint16_t pm1 = 0;

  uint16_t pm25 = 0;

  uint16_t pm10 = 0;

  bool valid = false;
};


// =====================================================================
// TEMPERATURE / HUMIDITY DATA
// =====================================================================

struct TempHumData {

  float temperature = NAN;

  float humidity = NAN;

  bool valid = false;
};


// =====================================================================
// GLOBAL SENSOR DATA
// =====================================================================

MQ7Data mq7;

MHZData mhz;

PMSData pms;

TempHumData tempHum;


// =====================================================================
// FUNCTION DECLARATIONS
// =====================================================================

// ---------------------------------------------------------------------
// MQ-7
// ---------------------------------------------------------------------

void readMQ7();

void calibrateR0();

void saveR0ToPrefs(float value);


// ---------------------------------------------------------------------
// MH-Z19B
// ---------------------------------------------------------------------

bool readMHZ19();


// ---------------------------------------------------------------------
// PMS7003
// ---------------------------------------------------------------------

bool readPMS7003();


// ---------------------------------------------------------------------
// Temperature / Humidity
// ---------------------------------------------------------------------

bool readTempHumidity();

float readTemperature();

float readHumidity();

bool resetTempHumiditySensor();


// ---------------------------------------------------------------------
// I2C
// ---------------------------------------------------------------------

bool checkI2CAddress(uint8_t address);

void scanI2C();


// ---------------------------------------------------------------------
// Display / Serial
// ---------------------------------------------------------------------

void printLiveData();


// ---------------------------------------------------------------------
// LittleFS CSV
// ---------------------------------------------------------------------

bool initCSV();

void appendCSV();

void dumpCSV();

void clearCSV();

void csvStatus();


// ---------------------------------------------------------------------
// Serial command handling
// ---------------------------------------------------------------------

void handleSerialCommands();


// ---------------------------------------------------------------------
// Time
// ---------------------------------------------------------------------

void setSystemTime(
  int year,
  int month,
  int day,
  int hour,
  int minute,
  int second
);

String getDateStr();

String getDayStr();

String getTimeStr();


// =====================================================================
// SETUP
// =====================================================================

void setup() {

  // -------------------------------------------------------------------
  // Serial
  // -------------------------------------------------------------------

  Serial.begin(115200);

  delay(1500);


  // -------------------------------------------------------------------
  // Startup banner
  // -------------------------------------------------------------------

  Serial.println();

  Serial.println(
    "======================================================"
  );

  Serial.println(
    "           ESP32 ENVIRONMENT MONITOR"
  );

  Serial.println(
    "======================================================"
  );

  Serial.println(
    "CO + CO2 + PM1.0 + PM2.5 + PM10"
  );

  Serial.println(
    "Temperature + Humidity"
  );

  Serial.println(
    "======================================================"
  );


  // ===================================================================
  // I2C INITIALIZATION
  // ===================================================================

  Wire.begin(
    I2C_SDA,
    I2C_SCL
  );

  Wire.setClock(100000);

  delay(100);


  Serial.println();

  Serial.println(
    "[I2C] Initializing I2C bus..."
  );

  Serial.printf(
    "[I2C] SDA = GPIO %d\n",
    I2C_SDA
  );

  Serial.printf(
    "[I2C] SCL = GPIO %d\n",
    I2C_SCL
  );


  // -------------------------------------------------------------------
  // Check 0x40 sensor
  // -------------------------------------------------------------------

  if (
    checkI2CAddress(
      TEMP_HUM_SENSOR_ADDR
    )
  ) {

    Serial.println(
      "[I2C] Temperature/Humidity sensor found at 0x40"
    );

  } else {

    Serial.println(
      "[I2C] WARNING: Temperature/Humidity sensor NOT found at 0x40"
    );
  }


  // -------------------------------------------------------------------
  // I2C sensor reset
  // -------------------------------------------------------------------

  resetTempHumiditySensor();


  // ===================================================================
  // MH-Z19B SERIAL
  // ===================================================================

  mhzSerial.begin(
    9600,
    SERIAL_8N1,
    MHZ_RX,
    MHZ_TX
  );


  Serial.println(
    "[MH-Z19B] Serial initialized."
  );


  // ===================================================================
  // PMS7003 SERIAL
  // ===================================================================

  pmsSerial.begin(
    9600,
    SERIAL_8N1,
    PMS_RX,
    PMS_TX
  );


  Serial.println(
    "[PMS7003] Serial initialized."
  );


  // ===================================================================
  // MQ-7 ADC
  // ===================================================================

  analogReadResolution(12);

  analogSetPinAttenuation(
    MQ7_PIN,
    ADC_11db
  );


  Serial.println(
    "[MQ-7] ADC initialized."
  );


  // ===================================================================
  // DEFAULT SYSTEM TIME
  // ===================================================================

  setSystemTime(
    2026,
    8,
    27,
    13,
    54,
    0
  );


  // ===================================================================
  // LOAD MQ-7 R0
  // ===================================================================

  prefs.begin(
    "mq7cal",
    false
  );


  mq7_R0 =
    prefs.getFloat(
      "r0",
      0.0f
    );


  if (
    mq7_R0 <= 0.0f
  ) {

    mq7_R0 =
      MQ7_DEFAULT_R0;


    Serial.printf(
      "MQ-7: Using Default R0 = %.1f ohm\n",
      mq7_R0
    );

  } else {

    Serial.printf(
      "MQ-7: Loaded R0 from Flash = %.1f ohm\n",
      mq7_R0
    );
  }


  // ===================================================================
  // LITTLEFS
  // ===================================================================

  csvReady =
    initCSV();


  if (csvReady) {

    Serial.println(
      "[CSV] LittleFS CSV logging ready."
    );

  } else {

    Serial.println(
      "[CSV] WARNING: LittleFS initialization failed."
    );
  }


  // ===================================================================
  // SERIAL COMMAND INFORMATION
  // ===================================================================

  Serial.println();

  Serial.println(
    "--------------- SERIAL COMMANDS ----------------"
  );

  Serial.println(
    "SET_TIME YYYY-MM-DD HH:MM:SS"
  );

  Serial.println(
    "TS <UNIX_TIMESTAMP>"
  );

  Serial.println(
    "CALIBRATE_R0"
  );

  Serial.println(
    "CSV_STATUS"
  );

  Serial.println(
    "CSV_DUMP"
  );

  Serial.println(
    "CSV_CLEAR"
  );

  Serial.println(
    "-------------------------------------------------"
  );


  // ===================================================================
  // INITIAL SENSOR READINGS
  // ===================================================================

  Serial.println();

  Serial.println(
    "[SYSTEM] Performing initial sensor readings..."
  );


  readMQ7();

  readMHZ19();

  readPMS7003();

  readTempHumidity();


  // ===================================================================
  // INITIAL OUTPUT
  // ===================================================================

  printLiveData();


  // ===================================================================
  // TIMER INITIALIZATION
  // ===================================================================

  lastSensorRead = millis();

  lastPrint = millis();

  lastCsvWrite = millis();


  Serial.println();

  Serial.println(
    "[SYSTEM] Monitoring started."
  );

  Serial.println(
    "======================================================"
  );
}


// =====================================================================
// MAIN LOOP
// =====================================================================

void loop() {

  unsigned long now =
    millis();


  // -------------------------------------------------------------------
  // Process serial commands continuously
  // -------------------------------------------------------------------

  handleSerialCommands();


  // -------------------------------------------------------------------
  // Read sensors every 2 seconds
  // -------------------------------------------------------------------

  if (
    now - lastSensorRead >=
    SENSOR_READ_INTERVAL_MS
  ) {

    lastSensorRead =
      now;


    readMQ7();

    readMHZ19();

    readPMS7003();

    readTempHumidity();
  }


  // -------------------------------------------------------------------
  // Print complete sensor data every 1 minute
  // -------------------------------------------------------------------

  if (
    now - lastPrint >=
    PRINT_INTERVAL_MS
  ) {

    lastPrint =
      now;


    printLiveData();
  }


  // -------------------------------------------------------------------
  // Save CSV every 1 minute
  // -------------------------------------------------------------------

  if (
    csvReady &&
    now - lastCsvWrite >=
    CSV_INTERVAL_MS
  ) {

    lastCsvWrite =
      now;


    appendCSV();
  }


  // -------------------------------------------------------------------
  // Small CPU delay
  // -------------------------------------------------------------------

  delay(10);
}


// =====================================================================
// TIME FUNCTIONS
// =====================================================================

void setSystemTime(
  int year,
  int month,
  int day,
  int hour,
  int minute,
  int second
) {

  struct tm tmData = {};


  tmData.tm_year =
    year - 1900;

  tmData.tm_mon =
    month - 1;

  tmData.tm_mday =
    day;

  tmData.tm_hour =
    hour;

  tmData.tm_min =
    minute;

  tmData.tm_sec =
    second;

  tmData.tm_isdst =
    0;


  time_t t =
    mktime(
      &tmData
    );


  struct timeval tv = {
    t,
    0
  };


  settimeofday(
    &tv,
    NULL
  );
}


// ---------------------------------------------------------------------
// Date
// ---------------------------------------------------------------------

String getDateStr() {

  time_t now =
    time(NULL);


  struct tm timeinfo;


  localtime_r(
    &now,
    &timeinfo
  );


  char buf[16];


  strftime(
    buf,
    sizeof(buf),
    "%Y-%m-%d",
    &timeinfo
  );


  return String(buf);
}


// ---------------------------------------------------------------------
// Day
// ---------------------------------------------------------------------

String getDayStr() {

  time_t now =
    time(NULL);


  struct tm timeinfo;


  localtime_r(
    &now,
    &timeinfo
  );


  char buf[16];


  strftime(
    buf,
    sizeof(buf),
    "%A",
    &timeinfo
  );


  return String(buf);
}


// ---------------------------------------------------------------------
// Time
// ---------------------------------------------------------------------

String getTimeStr() {

  time_t now =
    time(NULL);


  struct tm timeinfo;


  localtime_r(
    &now,
    &timeinfo
  );


  char buf[16];


  strftime(
    buf,
    sizeof(buf),
    "%H:%M:%S",
    &timeinfo
  );


  return String(buf);
}


// =====================================================================
// MQ-7 READ
// =====================================================================

void readMQ7() {

  uint32_t rawTotal = 0;

  uint64_t mvTotal = 0;


  // -------------------------------------------------------------------
  // Multiple ADC samples
  // -------------------------------------------------------------------

  for (
    int i = 0;
    i < MQ7_SAMPLES;
    i++
  ) {

    rawTotal +=
      analogRead(
        MQ7_PIN
      );


    mvTotal +=
      analogReadMilliVolts(
        MQ7_PIN
      );


    delay(2);
  }


  // -------------------------------------------------------------------
  // Average ADC voltage
  // -------------------------------------------------------------------

  float averageMV =
    mvTotal /
    (float)MQ7_SAMPLES;


  mq7.raw =
    rawTotal /
    MQ7_SAMPLES;


  mq7.adcVoltage =
    averageMV /
    1000.0f;


  // -------------------------------------------------------------------
  // Reconstruct MQ-7 sensor voltage
  // -------------------------------------------------------------------

  float dividerGain =
    (
      MQ7_DIVIDER_TOP_OHMS +
      MQ7_DIVIDER_BOTTOM_OHMS
    )
    /
    MQ7_DIVIDER_BOTTOM_OHMS;


  mq7.sensorVoltage =
    mq7.adcVoltage *
    dividerGain;


  // -------------------------------------------------------------------
  // Validate ADC voltage
  // -------------------------------------------------------------------

  mq7.valid =
    (
      mq7.adcVoltage > 0.01f &&
      mq7.adcVoltage < 3.35f
    );


  mq7.rs =
    NAN;

  mq7.ratio =
    NAN;

  mq7.ppm =
    NAN;

  mq7.ppmValid =
    false;


  // -------------------------------------------------------------------
  // Calculate Rs
  // -------------------------------------------------------------------

  if (
    mq7.sensorVoltage > 0.05f &&
    mq7.sensorVoltage < MQ7_VC
  ) {

    mq7.rs =
      MQ7_RL_OHMS *
      (
        (
          MQ7_VC /
          mq7.sensorVoltage
        )
        - 1.0f
      );
  }


  // -------------------------------------------------------------------
  // Active R0
  // -------------------------------------------------------------------

  float activeR0 =
    (
      mq7_R0 > 0.0f
    )
    ?
      mq7_R0
    :
      MQ7_DEFAULT_R0;


  // -------------------------------------------------------------------
  // Calculate CO concentration
  // -------------------------------------------------------------------

  if (
    !isnan(mq7.rs) &&
    mq7.rs > 0.0f &&
    activeR0 > 0.0f
  ) {

    mq7.ratio =
      mq7.rs /
      activeR0;


    if (
      mq7.ratio > 0.0f
    ) {

      mq7.ppm =
        MQ7_CO_CURVE_A *
        powf(
          mq7.ratio,
          MQ7_CO_CURVE_B
        );


      mq7.ppmValid =
        (
          isfinite(mq7.ppm) &&
          mq7.ppm >= 0.0f &&
          mq7.ppm <= 5000.0f
        );
    }
  }
}


// =====================================================================
// MQ-7 CALIBRATION
// =====================================================================

void calibrateR0() {

  Serial.println();

  Serial.println(
    "[CAL] Calibrating MQ-7 R0 in clean air..."
  );


  const int CAL_SAMPLES = 25;


  double sumRs = 0.0;

  int validCount = 0;


  for (
    int i = 0;
    i < CAL_SAMPLES;
    i++
  ) {

    readMQ7();


    if (
      !isnan(mq7.rs) &&
      mq7.rs > 0.0f
    ) {

      sumRs +=
        mq7.rs;

      validCount++;
    }


    delay(400);
  }


  if (
    validCount >= 10
  ) {

    float avgRs =
      sumRs /
      validCount;


    mq7_R0 =
      avgRs /
      27.0f;


    saveR0ToPrefs(
      mq7_R0
    );


    Serial.printf(
      "[CAL] SUCCESS! New R0 = %.1f ohm\n",
      mq7_R0
    );

    Serial.println(
      "[CAL] R0 saved to Flash."
    );

  } else {

    Serial.println(
      "[CAL] FAILED: Not enough valid readings."
    );
  }
}


// ---------------------------------------------------------------------
// Save R0
// ---------------------------------------------------------------------

void saveR0ToPrefs(
  float value
) {

  prefs.putFloat(
    "r0",
    value
  );
}


// =====================================================================
// MH-Z19B READ
// =====================================================================

bool readMHZ19() {

  const uint8_t command[9] = {

    0xFF,
    0x01,
    0x86,
    0x00,
    0x00,
    0x00,
    0x00,
    0x00,
    0x79
  };


  // -------------------------------------------------------------------
  // Clear old serial data
  // -------------------------------------------------------------------

  while (
    mhzSerial.available()
  ) {

    mhzSerial.read();
  }


  // -------------------------------------------------------------------
  // Send command
  // -------------------------------------------------------------------

  mhzSerial.write(
    command,
    9
  );

  mhzSerial.flush();


  uint8_t response[9];

  int received = 0;

  unsigned long start =
    millis();


  // -------------------------------------------------------------------
  // Receive 9-byte response
  // -------------------------------------------------------------------

  while (
    millis() - start < 300 &&
    received < 9
  ) {

    if (
      mhzSerial.available()
    ) {

      response[received++] =
        mhzSerial.read();
    }

    delay(2);
  }


  // -------------------------------------------------------------------
  // Validate frame
  // -------------------------------------------------------------------

  if (
    received == 9 &&
    response[0] == 0xFF &&
    response[1] == 0x86
  ) {

    uint8_t checksum = 0;


    for (
      int i = 1;
      i < 8;
      i++
    ) {

      checksum +=
        response[i];
    }


    checksum =
      0xFF -
      checksum +
      1;


    if (
      checksum ==
      response[8]
    ) {

      uint16_t co2Val =
        (
          (uint16_t)response[2]
          << 8
        )
        |
        response[3];


      if (
        co2Val >= 300 &&
        co2Val <= 5000
      ) {

        mhz.co2 =
          co2Val;


        mhz.temperature =
          response[4] - 40;


        mhz.valid =
          true;


        return true;
      }
    }
  }


  mhz.valid =
    false;


  return false;
}


// =====================================================================
// PMS7003 READ
// =====================================================================

bool readPMS7003() {

  /*
    PMS7003 32-byte frame:

    Byte 0-1:
      0x42 0x4D

    Byte 2-3:
      Frame length

    Atmospheric values:

    Byte 10-11:
      PM1.0

    Byte 12-13:
      PM2.5

    Byte 14-15:
      PM10

    Byte 30-31:
      Checksum
  */


  static uint8_t buffer[32];

  static int state = 0;

  static int index = 0;


  // -------------------------------------------------------------------
  // Process all available bytes
  // -------------------------------------------------------------------

  while (
    pmsSerial.available() > 0
  ) {

    uint8_t ch =
      pmsSerial.read();


    // ===============================================================
    // STATE 0
    // Looking for 0x42
    // ===============================================================

    if (
      state == 0
    ) {

      if (
        ch == 0x42
      ) {

        buffer[0] =
          ch;

        state =
          1;
      }
    }


    // ===============================================================
    // STATE 1
    // Looking for 0x4D
    // ===============================================================

    else if (
      state == 1
    ) {

      if (
        ch == 0x4D
      ) {

        buffer[1] =
          ch;

        index =
          2;

        state =
          2;

      } else {

        // -------------------------------------------------------------
        // If another 0x42 arrives, treat it as a new frame start.
        // -------------------------------------------------------------

        if (
          ch == 0x42
        ) {

          buffer[0] =
            ch;

          state =
            1;

        } else {

          state =
            0;
        }
      }
    }


    // ===============================================================
    // STATE 2
    // Receive remaining bytes
    // ===============================================================

    else if (
      state == 2
    ) {

      if (
        index < 32
      ) {

        buffer[index++] =
          ch;
      }


      // -------------------------------------------------------------
      // Complete frame
      // -------------------------------------------------------------

      if (
        index >= 32
      ) {

        state =
          0;


        // ===========================================================
        // Validate frame length
        // ===========================================================

        uint16_t frameLength =
          (
            (uint16_t)buffer[2]
            << 8
          )
          |
          buffer[3];


        if (
          frameLength != 28
        ) {

          return pms.valid;
        }


        // ===========================================================
        // Calculate checksum
        // ===========================================================

        uint16_t sum = 0;


        for (
          int i = 0;
          i < 30;
          i++
        ) {

          sum +=
            buffer[i];
        }


        uint16_t checksum =
          (
            (uint16_t)buffer[30]
            << 8
          )
          |
          buffer[31];


        // ===========================================================
        // Verify checksum
        // ===========================================================

        if (
          sum != checksum
        ) {

          return pms.valid;
        }


        // ===========================================================
        // PM1.0 ATMOSPHERIC
        // ===========================================================

        pms.pm1 =
          (
            (uint16_t)buffer[10]
            << 8
          )
          |
          buffer[11];


        // ===========================================================
        // PM2.5 ATMOSPHERIC
        // ===========================================================

        pms.pm25 =
          (
            (uint16_t)buffer[12]
            << 8
          )
          |
          buffer[13];


        // ===========================================================
        // PM10 ATMOSPHERIC
        // ===========================================================

        pms.pm10 =
          (
            (uint16_t)buffer[14]
            << 8
          )
          |
          buffer[15];


        pms.valid =
          true;


        return true;
      }
    }
  }


  return pms.valid;
}


// =====================================================================
// TEMPERATURE / HUMIDITY SENSOR RESET
// =====================================================================

bool resetTempHumiditySensor() {

  // -------------------------------------------------------------------
  // The 0x40 sensor used by your working test code supports
  // the 0xFE software reset command.
  // -------------------------------------------------------------------

  if (
    !checkI2CAddress(
      TEMP_HUM_SENSOR_ADDR
    )
  ) {

    return false;
  }


  Wire.beginTransmission(
    TEMP_HUM_SENSOR_ADDR
  );


  Wire.write(
    0xFE
  );


  uint8_t result =
    Wire.endTransmission();


  if (
    result != 0
  ) {

    Serial.println(
      "[I2C] Sensor reset command failed."
    );

    return false;
  }


  // -------------------------------------------------------------------
  // Give sensor enough time after reset.
  // -------------------------------------------------------------------

  delay(20);


  Serial.println(
    "[I2C] 0x40 sensor reset successful."
  );


  return true;
}


// =====================================================================
// TEMPERATURE / HUMIDITY READ
// =====================================================================

bool readTempHumidity() {

  // -------------------------------------------------------------------
  // Verify 0x40 device
  // -------------------------------------------------------------------

  if (
    !checkI2CAddress(
      TEMP_HUM_SENSOR_ADDR
    )
  ) {

    tempHum.valid =
      false;


    return false;
  }


  // -------------------------------------------------------------------
  // Read temperature
  // -------------------------------------------------------------------

  float temp =
    readTemperature();


  // -------------------------------------------------------------------
  // Read humidity
  // -------------------------------------------------------------------

  float hum =
    readHumidity();


  // -------------------------------------------------------------------
  // Validate both values
  // -------------------------------------------------------------------

  if (
    isnan(temp) ||
    isnan(hum)
  ) {

    tempHum.valid =
      false;


    return false;
  }


  // -------------------------------------------------------------------
  // Store valid readings
  // -------------------------------------------------------------------

  tempHum.temperature =
    temp;


  tempHum.humidity =
    constrain(
      hum,
      0.0f,
      100.0f
    );


  tempHum.valid =
    true;


  return true;
}


// =====================================================================
// TEMPERATURE READ
// =====================================================================

float readTemperature() {

  // -------------------------------------------------------------------
  // Trigger temperature measurement.
  //
  // This is exactly the command used by your working 0x40 test code.
  // -------------------------------------------------------------------

  Wire.beginTransmission(
    TEMP_HUM_SENSOR_ADDR
  );


  Wire.write(
    0xF3
  );


  if (
    Wire.endTransmission() != 0
  ) {

    return NAN;
  }


  // -------------------------------------------------------------------
  // Wait for measurement.
  //
  // 100 ms is intentionally used because this matches the
  // working standalone test supplied by you.
  // -------------------------------------------------------------------

  delay(100);


  // -------------------------------------------------------------------
  // Request:
  //   2 bytes measurement
  //   1 byte CRC
  // -------------------------------------------------------------------

  int received =
    Wire.requestFrom(
      (int)TEMP_HUM_SENSOR_ADDR,
      3
    );


  if (
    received != 3
  ) {

    return NAN;
  }


  // -------------------------------------------------------------------
  // Read raw 16-bit value
  // -------------------------------------------------------------------

  uint16_t raw =
    (
      (uint16_t)Wire.read()
      << 8
    );


  raw |=
    Wire.read();


  // -------------------------------------------------------------------
  // Read and discard CRC.
  //
  // This matches the working test code.
  // -------------------------------------------------------------------

  Wire.read();


  // -------------------------------------------------------------------
  // Clear status bits.
  // -------------------------------------------------------------------

  raw &=
    0xFFFC;


  // -------------------------------------------------------------------
  // Convert raw value to °C.
  // -------------------------------------------------------------------

  float temperature =
    -46.85f +
    (
      175.72f *
      (float)raw /
      65536.0f
    );


  // -------------------------------------------------------------------
  // Basic sanity check.
  // -------------------------------------------------------------------

  if (
    !isfinite(temperature) ||
    temperature < -40.0f ||
    temperature > 125.0f
  ) {

    return NAN;
  }


  return temperature;
}


// =====================================================================
// HUMIDITY READ
// =====================================================================

float readHumidity() {

  // -------------------------------------------------------------------
  // Trigger humidity measurement.
  //
  // This is exactly the command used by your working test code.
  // -------------------------------------------------------------------

  Wire.beginTransmission(
    TEMP_HUM_SENSOR_ADDR
  );


  Wire.write(
    0xF5
  );


  if (
    Wire.endTransmission() != 0
  ) {

    return NAN;
  }


  // -------------------------------------------------------------------
  // Wait for measurement.
  // -------------------------------------------------------------------

  delay(100);


  // -------------------------------------------------------------------
  // Request:
  //   2 bytes measurement
  //   1 byte CRC
  // -------------------------------------------------------------------

  int received =
    Wire.requestFrom(
      (int)TEMP_HUM_SENSOR_ADDR,
      3
    );


  if (
    received != 3
  ) {

    return NAN;
  }


  // -------------------------------------------------------------------
  // Read raw 16-bit value
  // -------------------------------------------------------------------

  uint16_t raw =
    (
      (uint16_t)Wire.read()
      << 8
    );


  raw |=
    Wire.read();


  // -------------------------------------------------------------------
  // Read and discard CRC.
  // -------------------------------------------------------------------

  Wire.read();


  // -------------------------------------------------------------------
  // Clear status bits.
  // -------------------------------------------------------------------

  raw &=
    0xFFFC;


  // -------------------------------------------------------------------
  // Convert raw value to %RH.
  // -------------------------------------------------------------------

  float humidity =
    -6.0f +
    (
      125.0f *
      (float)raw /
      65536.0f
    );


  // -------------------------------------------------------------------
  // Basic sanity check.
  // -------------------------------------------------------------------

  if (
    !isfinite(humidity) ||
    humidity < 0.0f ||
    humidity > 100.0f
  ) {

    return NAN;
  }


  return humidity;
}


// =====================================================================
// PRINT LIVE DATA
// =====================================================================

void printLiveData() {

  Serial.println();

  Serial.println(
    "======================================================"
  );

  Serial.println(
    "              ENVIRONMENT LIVE DATA"
  );

  Serial.println(
    "======================================================"
  );


  // -------------------------------------------------------------------
  // Date / Day / Time
  // -------------------------------------------------------------------

  Serial.printf(
    "Date & Time     : %s (%s) %s\n",
    getDateStr().c_str(),
    getDayStr().c_str(),
    getTimeStr().c_str()
  );


  Serial.println(
    "------------------------------------------------------"
  );


  // ===================================================================
  // CO
  // ===================================================================

  if (
    mq7.ppmValid
  ) {

    Serial.printf(
      "CO (MQ-7)       : %.3f ppm\n",
      mq7.ppm
    );

  } else {

    Serial.println(
      "CO (MQ-7)       : READ FAIL"
    );
  }


  // ===================================================================
  // CO2
  // ===================================================================

  if (
    mhz.valid
  ) {

    Serial.printf(
      "CO2 (MH-Z19B)   : %u ppm\n",
      mhz.co2
    );

  } else {

    Serial.println(
      "CO2 (MH-Z19B)   : READ FAIL"
    );
  }


  // ===================================================================
  // PM1.0
  // ===================================================================

  if (
    pms.valid
  ) {

    Serial.printf(
      "PM1.0 (PMS7003) : %u ug/m3\n",
      pms.pm1
    );

  } else {

    Serial.println(
      "PM1.0 (PMS7003) : READ FAIL"
    );
  }


  // ===================================================================
  // PM2.5
  // ===================================================================

  if (
    pms.valid
  ) {

    Serial.printf(
      "PM2.5 (PMS7003) : %u ug/m3\n",
      pms.pm25
    );

  } else {

    Serial.println(
      "PM2.5 (PMS7003) : READ FAIL"
    );
  }


  // ===================================================================
  // PM10
  // ===================================================================

  if (
    pms.valid
  ) {

    Serial.printf(
      "PM10 (PMS7003)  : %u ug/m3\n",
      pms.pm10
    );

  } else {

    Serial.println(
      "PM10 (PMS7003)  : READ FAIL"
    );
  }


  // ===================================================================
  // TEMPERATURE
  // ===================================================================

  if (
    tempHum.valid
  ) {

    Serial.printf(
      "Temperature     : %.2f C\n",
      tempHum.temperature
    );

  } else {

    Serial.println(
      "Temperature     : READ FAIL"
    );
  }


  // ===================================================================
  // HUMIDITY
  // ===================================================================

  if (
    tempHum.valid
  ) {

    Serial.printf(
      "Humidity        : %.2f %%RH\n",
      tempHum.humidity
    );

  } else {

    Serial.println(
      "Humidity        : READ FAIL"
    );
  }


  Serial.println(
    "------------------------------------------------------"
  );


  // -------------------------------------------------------------------
  // CSV information
  // -------------------------------------------------------------------

  Serial.printf(
    "CSV rows saved  : %lu\n",
    (unsigned long)csvRowsSaved
  );


  Serial.println(
    "CSV file        : /environment.csv"
  );


  Serial.println(
    "======================================================"
  );
}


// =====================================================================
// LITTLEFS CSV INITIALIZATION
// =====================================================================

bool initCSV() {

  // -------------------------------------------------------------------
  // Mount LittleFS
  // -------------------------------------------------------------------

  if (
    !LittleFS.begin(true)
  ) {

    return false;
  }


  // -------------------------------------------------------------------
  // Create CSV if it doesn't exist.
  //
  // IMPORTANT:
  // This format contains all seven sensor values.
  // -------------------------------------------------------------------

  if (
    !LittleFS.exists(
      CSV_FILE
    )
  ) {

    File file =
      LittleFS.open(
        CSV_FILE,
        FILE_WRITE
      );


    if (!file) {

      return false;
    }


    file.println(
      "date,day,time,co_ppm,co2_ppm,pm1_ug_m3,pm25_ug_m3,pm10_ug_m3,temperature_c,humidity_rh"
    );


    file.close();
  }


  return true;
}


// =====================================================================
// APPEND DATA TO LITTLEFS CSV
// =====================================================================

void appendCSV() {

  File file =
    LittleFS.open(
      CSV_FILE,
      FILE_APPEND
    );


  if (!file) {

    Serial.println(
      "[CSV] ERROR: Unable to open CSV file."
    );


    return;
  }


  // -------------------------------------------------------------------
  // Date
  // -------------------------------------------------------------------

  file.print(
    getDateStr()
  );

  file.print(",");


  // -------------------------------------------------------------------
  // Day
  // -------------------------------------------------------------------

  file.print(
    getDayStr()
  );

  file.print(",");


  // -------------------------------------------------------------------
  // Time
  // -------------------------------------------------------------------

  file.print(
    getTimeStr()
  );

  file.print(",");


  // -------------------------------------------------------------------
  // CO
  // -------------------------------------------------------------------

  if (
    mq7.ppmValid
  ) {

    file.print(
      mq7.ppm,
      3
    );

  } else {

    file.print(
      "NA"
    );
  }

  file.print(",");


  // -------------------------------------------------------------------
  // CO2
  // -------------------------------------------------------------------

  if (
    mhz.valid
  ) {

    file.print(
      mhz.co2
    );

  } else {

    file.print(
      "NA"
    );
  }

  file.print(",");


  // -------------------------------------------------------------------
  // PM1.0
  // -------------------------------------------------------------------

  if (
    pms.valid
  ) {

    file.print(
      pms.pm1
    );

  } else {

    file.print(
      "NA"
    );
  }

  file.print(",");


  // -------------------------------------------------------------------
  // PM2.5
  // -------------------------------------------------------------------

  if (
    pms.valid
  ) {

    file.print(
      pms.pm25
    );

  } else {

    file.print(
      "NA"
    );
  }

  file.print(",");


  // -------------------------------------------------------------------
  // PM10
  // -------------------------------------------------------------------

  if (
    pms.valid
  ) {

    file.print(
      pms.pm10
    );

  } else {

    file.print(
      "NA"
    );
  }

  file.print(",");


  // -------------------------------------------------------------------
  // Temperature
  // -------------------------------------------------------------------

  if (
    tempHum.valid
  ) {

    file.print(
      tempHum.temperature,
      2
    );

  } else {

    file.print(
      "NA"
    );
  }

  file.print(",");


  // -------------------------------------------------------------------
  // Humidity
  // -------------------------------------------------------------------

  if (
    tempHum.valid
  ) {

    file.println(
      tempHum.humidity,
      2
    );

  } else {

    file.println(
      "NA"
    );
  }


  file.close();


  csvRowsSaved++;


  Serial.println(
    "[CSV] Reading saved to LittleFS."
  );
}


// =====================================================================
// CSV STATUS
// =====================================================================

void csvStatus() {

  Serial.println();

  Serial.println(
    "--------------- CSV STATUS ----------------"
  );


  Serial.printf(
    "Total Flash : %u bytes\n",
    (unsigned int)LittleFS.totalBytes()
  );


  Serial.printf(
    "Used Flash  : %u bytes\n",
    (unsigned int)LittleFS.usedBytes()
  );


  Serial.printf(
    "Rows Saved  : %lu\n",
    (unsigned long)csvRowsSaved
  );


  if (
    LittleFS.exists(
      CSV_FILE
    )
  ) {

    File file =
      LittleFS.open(
        CSV_FILE,
        FILE_READ
      );


    if (file) {

      Serial.printf(
        "CSV File Size: %u bytes\n",
        (unsigned int)file.size()
      );


      file.close();
    }
  }


  Serial.println(
    "-------------------------------------------"
  );
}


// =====================================================================
// CSV DUMP
// =====================================================================

void dumpCSV() {

  File file =
    LittleFS.open(
      CSV_FILE,
      FILE_READ
    );


  if (!file) {

    Serial.println(
      "CSV file unavailable!"
    );


    return;
  }


  Serial.println();

  Serial.println(
    "================ CSV BEGIN ================"
  );


  while (
    file.available()
  ) {

    Serial.write(
      file.read()
    );
  }


  file.close();


  Serial.println();

  Serial.println(
    "================= CSV END ================="
  );
}


// =====================================================================
// CSV CLEAR
// =====================================================================

void clearCSV() {

  if (
    LittleFS.exists(
      CSV_FILE
    )
  ) {

    LittleFS.remove(
      CSV_FILE
    );
  }


  csvRowsSaved =
    0;


  csvReady =
    initCSV();


  Serial.println(
    "CSV File Cleared."
  );
}


// =====================================================================
// SERIAL COMMAND HANDLER
// =====================================================================

void handleSerialCommands() {

  static String cmd = "";


  while (
    Serial.available()
  ) {

    char c =
      (char)Serial.read();


    // -----------------------------------------------------------------
    // Command complete
    // -----------------------------------------------------------------

    if (
      c == '\n' ||
      c == '\r'
    ) {

      cmd.trim();


      if (
        cmd.length() > 0
      ) {

        // =============================================================
        // SET_TIME
        // =============================================================

        if (
          cmd.startsWith("SET_TIME") ||
          cmd.startsWith("set_time")
        ) {

          int y;
          int m;
          int d;

          int hh;
          int mm;
          int ss;


          if (
            sscanf(
              cmd.c_str(),
              "%*s %d-%d-%d %d:%d:%d",
              &y,
              &m,
              &d,
              &hh,
              &mm,
              &ss
            ) == 6
          ) {

            setSystemTime(
              y,
              m,
              d,
              hh,
              mm,
              ss
            );


            Serial.printf(
              "[RTC] Time Updated: %s (%s) %s\n",
              getDateStr().c_str(),
              getDayStr().c_str(),
              getTimeStr().c_str()
            );

          } else {

            Serial.println(
              "[RTC] Format: SET_TIME YYYY-MM-DD HH:MM:SS"
            );
          }
        }


        // =============================================================
        // UNIX TIMESTAMP
        // =============================================================

        else if (
          cmd.startsWith("TS ") ||
          cmd.startsWith("ts ")
        ) {

          time_t ts =
            atol(
              cmd.substring(3).c_str()
            );


          if (
            ts > 1700000000
          ) {

            struct timeval tv = {
              ts,
              0
            };


            settimeofday(
              &tv,
              NULL
            );


            Serial.printf(
              "[RTC] Timestamp Sync: %s (%s) %s\n",
              getDateStr().c_str(),
              getDayStr().c_str(),
              getTimeStr().c_str()
            );
          }
        }


        // =============================================================
        // OTHER COMMANDS
        // =============================================================

        else {

          cmd.toUpperCase();


          if (
            cmd == "CSV_STATUS"
          ) {

            csvStatus();
          }


          else if (
            cmd == "CSV_DUMP"
          ) {

            dumpCSV();
          }


          else if (
            cmd == "CSV_CLEAR"
          ) {

            clearCSV();
          }


          else if (
            cmd == "CALIBRATE_R0"
          ) {

            calibrateR0();
          }


          else if (
            cmd == "I2C_SCAN"
          ) {

            scanI2C();
          }


          else {

            Serial.print(
              "Unknown Command: "
            );

            Serial.println(
              cmd
            );
          }
        }
      }


      // ----------------------------------------------------------------
      // Reset command buffer
      // ----------------------------------------------------------------

      cmd = "";
    }


    else {

      cmd += c;


      // ----------------------------------------------------------------
      // Prevent unlimited String growth.
      // ----------------------------------------------------------------

      if (
        cmd.length() > 80
      ) {

        cmd = "";
      }
    }
  }
}


// =====================================================================
// I2C ADDRESS CHECK
// =====================================================================

bool checkI2CAddress(
  uint8_t address
) {

  Wire.beginTransmission(
    address
  );


  return (
    Wire.endTransmission() == 0
  );
}


// =====================================================================
// I2C SCAN
// =====================================================================

void scanI2C() {

  Serial.println();

  Serial.println(
    "Scanning I2C bus..."
  );


  int devicesFound = 0;


  for (
    uint8_t address = 1;
    address < 127;
    address++
  ) {

    Wire.beginTransmission(
      address
    );


    if (
      Wire.endTransmission() == 0
    ) {

      Serial.printf(
        "I2C device found at 0x%02X\n",
        address
      );


      devicesFound++;
    }
  }


  if (
    devicesFound == 0
  ) {

    Serial.println(
      "No I2C devices found."
    );

  } else {

    Serial.printf(
      "I2C devices found: %d\n",
      devicesFound
    );
  }
}