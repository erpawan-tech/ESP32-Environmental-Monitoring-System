# ESP32 Environmental Monitoring System

An ESP32 air-quality monitor that measures **CO, CO₂, PM1.0, PM2.5, PM10, temperature and humidity**, logs a reading every minute and shows it live on a desktop dashboard. It ran 24×7 for 8 days, outdoors and then indoors, and logged **11,400 readings**; the data and its analysis are in this repo.

<p align="center">
  <img src="docs/dashboard-on-laptop.jpg" width="520" alt="Live dashboard on a laptop showing CO, CO2, PM and temperature/humidity cards">
</p>

## Hardware

| Sensor | Measures | Interface | ESP32 pins |
|---|---|---|---|
| MQ-7 | CO (ppm) | Analog, via 1 kΩ / 2 kΩ divider | GPIO 34 |
| MH-Z19B | CO₂ (ppm), NDIR | UART2 @ 9600 | RX 26, TX 27 |
| PMS7003 | PM1.0 / PM2.5 / PM10 (µg/m³) | UART1 @ 9600 | RX 18, TX 19 |
| Si7021-type sensor at 0x40 | Temperature, humidity | I²C @ 100 kHz | SDA 21, SCL 22 |

The MQ-7 runs from 5 V; its output goes through the divider so the ESP32 ADC never sees more than 3.3 V, and the firmware scales the reading back up.

## How it works

```
 sensors ──► ESP32 firmware ──USB serial──► logger.py ──► CSV ──► dashboard.py (live)
                │                                          └────► analysis/analyze.py (charts)
                └─► /environment.csv on LittleFS (backup copy on the board)
```

- **Firmware** (`firmware/firmware.ino`, Arduino): reads every sensor every 2 s, validates each frame (MH-Z19B and PMS7003 checksums, PMS frame length, I²C ACK, range checks) and every minute prints a block over serial and appends a row to a CSV in LittleFS flash.
- **Logger** (`software/logger.py`): reads the serial block, timestamps it with the PC clock and appends it to `data/sensor_data.csv`. It sets the board's clock on connect and reconnects by itself if the cable is unplugged.
- **Dashboard** (`software/dashboard.py`, Tkinter): shows the newest reading, refreshes every 2 s and flags the data as stale if no new row has arrived for 3 minutes.

### Serial commands (115200 baud)

| Command | Action |
|---|---|
| `SET_TIME YYYY-MM-DD HH:MM:SS` / `TS <unix>` | set the clock |
| `CALIBRATE_R0` | calibrate the MQ-7 in clean air; R0 is kept in flash |
| `CSV_STATUS` / `CSV_DUMP` / `CSV_CLEAR` | inspect, print or wipe the on-board CSV |
| `I2C_SCAN` | list I²C devices |

## Run it

```bash
pip install -r requirements.txt

# 1. Flash firmware/firmware.ino with the Arduino IDE (board: ESP32 Dev Module)
# 2. Log the serial output (use your port; --section labels the placement)
python software/logger.py --port COM5 --section Indoor
# 3. In a second terminal, open the dashboard
python software/dashboard.py data/sensor_data.csv
# 4. Charts and a summary from any logged CSV
python analysis/analyze.py data/sensor_data_clean.csv
```

## Results: 8 days of data

`data/sensor_data_clean.csv` holds one reading a minute from **1 to 9 September 2026**: outdoors for the first 29 hours, then indoors in an office. There is one gap of about an hour on 3 September.

![Time series](docs/timeseries.png)

![Average by hour of day](docs/daily-profile.png)

| | Outdoor (median) | Indoor (median) | Peak |
|---|---|---|---|
| PM2.5 (µg/m³) | 36 | 40 | 969 (3 Sep, 09:35) |
| PM10 (µg/m³) | 44 | 49 | 1266 (3 Sep, 09:37) |
| CO₂ (ppm) | 407 | 410 | 1188 (5 Sep, 17:19) |
| Temperature (°C) | 33.7 | 30.4 | 34.7 |
| Humidity (%RH) | 68.6 | 73.0 | 83.5 |

What the data shows:

- **Particulates spike every working morning at about 09:00.** The hourly mean PM2.5 jumps from about 45 to 165 µg/m³ between 08:00 and 09:00 on Monday to Saturday, then falls back within two hours. On Sunday there is no spike. The timing points to cleaning or sweeping when the office opens.
- **CO₂ follows occupancy.** At night it sits at the outdoor baseline (about 410 ppm). On working days it climbs from about 09:00 to a peak of 700–1200 ppm at 17:00, then drops once people leave. On Sunday it stays flat. It went above 1000 ppm, the usual ventilation guideline, for 62 minutes, all on 5 September.
- **Temperature and humidity drop during working hours**, by about 2–4 °C and 5–10 %RH. That is the air conditioning running.
- PM2.5 was above India's 24-hour limit of 60 µg/m³ for 874 of 11,400 minutes (about 8 %). Nearly all of those minutes fall in the morning spikes.
- CO stayed between 0.2 and 0.5 ppm, which is clean air. The MQ-7 is not heater-cycled here, so treat its value as an indicator rather than a calibrated measurement. Its baseline shifted after the gap on 3 September.

## Repository layout

```
firmware/firmware.ino      ESP32 firmware (Arduino)
software/logger.py         serial → CSV logger
software/dashboard.py      live Tkinter dashboard
analysis/analyze.py        summary statistics and charts
data/sensor_data_clean.csv 8 days of 1-minute readings
docs/                      dashboard photo and charts
```

## License

[MIT](LICENSE) (c) 2026 Pawan Singh.
