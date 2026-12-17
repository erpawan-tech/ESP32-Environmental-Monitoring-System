"""Log the ESP32 environment monitor's serial output to a CSV file.

The firmware prints a block like this once a minute:

    CO (MQ-7)       : 0.192 ppm
    CO2 (MH-Z19B)   : 487 ppm
    PM1.0 (PMS7003) : 90 ug/m3
    PM2.5 (PMS7003) : 161 ug/m3
    PM10 (PMS7003)  : 180 ug/m3
    Temperature     : 27.38 C
    Humidity        : 60.14 %RH
    CSV rows saved  : 12

This script reads those lines, stamps each block with the PC's clock and
appends one row to the CSV that dashboard.py and analysis/analyze.py read.
A value the firmware reports as READ FAIL is written as an empty cell.

Usage:
    python software/logger.py --port COM5
    python software/logger.py --port /dev/ttyUSB0 --out data/sensor_data.csv --section Indoor
"""

import argparse
import csv
import os
import re
import sys
import time
from datetime import datetime

import serial  # pyserial

HEADER = [
    "Timestamp", "CO (ppm)", "CO2 (ppm)", "PM1.0 (µg/m³)", "PM2.5 (µg/m³)",
    "PM10 (µg/m³)", "Temperature (°C)", "Humidity (%RH)",
]

# Serial label prefix -> CSV column
FIELDS = {
    "CO (MQ-7)": "CO (ppm)",
    "CO2 (MH-Z19B)": "CO2 (ppm)",
    "PM1.0 (PMS7003)": "PM1.0 (µg/m³)",
    "PM2.5 (PMS7003)": "PM2.5 (µg/m³)",
    "PM10 (PMS7003)": "PM10 (µg/m³)",
    "Temperature": "Temperature (°C)",
    "Humidity": "Humidity (%RH)",
}

LINE = re.compile(r"^(?P<label>.+?)\s*:\s*(?P<value>-?\d+(?:\.\d+)?|READ FAIL)")


def open_csv(path, section):
    new = not os.path.exists(path) or os.path.getsize(path) == 0
    f = open(path, "a", newline="", encoding="utf-8")
    writer = csv.writer(f)
    if new:
        writer.writerow(HEADER)
    if section:
        # A marker row: analysis/analyze.py treats every row after it as this placement.
        writer.writerow([f"{section} Reading"] + [""] * (len(HEADER) - 1))
    f.flush()
    return f, writer


def sync_clock(port):
    """Set the ESP32's clock to the PC's local time so its own CSV matches ours."""
    now = datetime.now().strftime("%Y-%m-%d %H:%M:%S")
    port.write(f"SET_TIME {now}\n".encode())


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port", required=True, help="serial port, e.g. COM5 or /dev/ttyUSB0")
    ap.add_argument("--baud", type=int, default=115200)
    ap.add_argument("--out", default="data/sensor_data.csv", help="CSV file to append to")
    ap.add_argument("--section", help="label for this placement, e.g. Indoor or Outdoor")
    ap.add_argument("--no-sync", action="store_true", help="do not set the ESP32 clock on connect")
    ap.add_argument("--quiet", action="store_true", help="do not echo the serial output")
    args = ap.parse_args()

    os.makedirs(os.path.dirname(os.path.abspath(args.out)), exist_ok=True)
    f, writer = open_csv(args.out, args.section)
    block = {}
    rows = 0

    while True:
        try:
            with serial.Serial(args.port, args.baud, timeout=1) as port:
                print(f"[logger] connected to {args.port}, writing {args.out}")
                time.sleep(2)                      # the board may reset when the port opens
                if not args.no_sync:
                    sync_clock(port)
                while True:
                    raw = port.readline()
                    if not raw:
                        continue
                    line = raw.decode("utf-8", errors="replace").rstrip()
                    if not args.quiet:
                        print(line)
                    if line.startswith("CSV rows saved"):
                        if block:
                            row = [datetime.now().strftime("%Y-%m-%d %H:%M:%S")]
                            row += [block.get(col, "") for col in HEADER[1:]]
                            writer.writerow(row)
                            f.flush()
                            rows += 1
                            print(f"[logger] row {rows} saved")
                        block = {}
                        continue
                    m = LINE.match(line)
                    if m and m["label"].strip() in FIELDS:
                        value = m["value"]
                        block[FIELDS[m["label"].strip()]] = "" if value == "READ FAIL" else value
        except serial.SerialException as e:
            print(f"[logger] serial error: {e}; retrying in 5 s", file=sys.stderr)
            block = {}
            time.sleep(5)
        except KeyboardInterrupt:
            print(f"\n[logger] stopped after {rows} rows")
            f.close()
            return


if __name__ == "__main__":
    main()
