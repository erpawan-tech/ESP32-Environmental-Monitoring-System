"""Live dashboard for the ESP32 environment monitor.

Shows the newest row of the CSV written by logger.py and refreshes every
2 seconds. It also reads the firmware's own LittleFS CSV (CSV_DUMP output)
and the older short column names, so any of the three formats works.

Usage:
    python software/dashboard.py [data/sensor_data.csv]
"""

import csv
import io
import os
import sys
import tkinter as tk
from datetime import datetime

CSV_FILE = sys.argv[1] if len(sys.argv) > 1 else "data/sensor_data.csv"
REFRESH_MS = 2000
STALE_AFTER_S = 180     # the logger writes once a minute; 3 missed rows = stale
TAIL_BYTES = 8192       # only the end of the file is needed for the newest row

# card key -> (title, unit, decimals, accepted column names)
CARDS = {
    "co":   ("CO", "ppm", 3, ["CO (ppm)", "CO", "co_ppm"]),
    "co2":  ("CO₂", "ppm", 0, ["CO2 (ppm)", "CO2", "co2_ppm"]),
    "pm1":  ("PM1.0", "µg/m³", 0, ["PM1.0 (µg/m³)", "PM1.0", "pm1_ug_m3"]),
    "pm25": ("PM2.5", "µg/m³", 0, ["PM2.5 (µg/m³)", "PM2.5", "pm25_ug_m3"]),
    "pm10": ("PM10", "µg/m³", 0, ["PM10 (µg/m³)", "PM10", "pm10_ug_m3"]),
    "temp": ("Temperature", "°C", 2, ["Temperature (°C)", "Temperature", "temperature_c"]),
    "rh":   ("Humidity", "%RH", 2, ["Humidity (%RH)", "Humidity", "humidity_rh"]),
}
LAYOUT = [("co", 0, 0), ("co2", 0, 1), ("pm1", 0, 2),
          ("pm25", 1, 0), ("pm10", 1, 1), ("temp", 1, 2), ("rh", 2, 1)]


def pick(row, names):
    for name in names:
        value = (row.get(name) or "").strip()
        if value and value != "NA":
            return value
    return ""


def timestamp_of(row):
    if row.get("Timestamp"):
        return row["Timestamp"].strip()
    if row.get("date") and row.get("time"):
        return f"{row['date']} {row['time']}"
    return ""


def latest_row(path):
    """Return the newest row that holds a reading (marker rows are skipped)."""
    with open(path, "rb") as f:
        header = f.readline().decode("utf-8", errors="replace")
        f.seek(0, os.SEEK_END)
        size = f.tell()
        f.seek(max(len(header.encode()), size - TAIL_BYTES))
        tail = f.read().decode("utf-8", errors="replace")
    lines = tail.splitlines()
    if size > TAIL_BYTES:
        lines = lines[1:]                     # first line may be cut in half
    for row in reversed(list(csv.DictReader(io.StringIO(header + "\n".join(lines))))):
        if any(pick(row, names) for *_, names in CARDS.values()):
            return row
    return None


def update_dashboard():
    try:
        if not os.path.exists(CSV_FILE):
            status.config(text=f"CSV FILE NOT FOUND: {CSV_FILE}", fg="red")
        else:
            row = latest_row(CSV_FILE)
            if row is None:
                status.config(text="WAITING FOR SENSOR DATA...", fg="yellow")
            else:
                for key, (_, _, decimals, names) in CARDS.items():
                    value = pick(row, names)
                    values[key].config(text=f"{float(value):.{decimals}f}" if value else "--")
                ts = timestamp_of(row)
                last_update.config(text=f"Last Update: {ts or '--'}")
                age = None
                try:
                    age = (datetime.now() - datetime.strptime(ts, "%Y-%m-%d %H:%M:%S")).total_seconds()
                except ValueError:
                    pass
                if age is not None and age > STALE_AFTER_S:
                    status.config(text=f"● DATA STALE (last reading {int(age // 60)} min ago)", fg="orange")
                else:
                    status.config(text="● SENSOR DATA LIVE", fg="#00ff88")
    except Exception as e:  # keep the window alive whatever the file holds
        status.config(text="CSV READ ERROR", fg="red")
        print("Dashboard error:", e)
    root.after(REFRESH_MS, update_dashboard)


def create_card(parent, title, unit, row, column):
    frame = tk.Frame(parent, bg="#1c2733", width=250, height=150, bd=2, relief="ridge")
    frame.grid(row=row, column=column, padx=15, pady=15)
    frame.grid_propagate(False)
    frame.pack_propagate(False)
    tk.Label(frame, text=title, font=("Arial", 16, "bold"), fg="white", bg="#1c2733").pack(pady=(12, 3))
    value = tk.Label(frame, text="--", font=("Arial", 28, "bold"), fg="#00ff88", bg="#1c2733")
    value.pack()
    tk.Label(frame, text=unit, font=("Arial", 11), fg="#aaaaaa", bg="#1c2733").pack()
    return value


root = tk.Tk()
root.title("Air Quality Sensor Dashboard")
root.geometry("1000x700")
root.configure(bg="#101820")

tk.Label(root, text="AIR QUALITY MONITOR", font=("Arial", 28, "bold"),
         fg="white", bg="#101820").pack(pady=(20, 5))
status = tk.Label(root, text="Connecting to sensor data...", font=("Arial", 14), fg="yellow", bg="#101820")
status.pack()

grid = tk.Frame(root, bg="#101820")
grid.pack(pady=20)
values = {key: create_card(grid, CARDS[key][0], CARDS[key][1], r, c) for key, r, c in LAYOUT}

last_update = tk.Label(root, text="Last Update: --", font=("Arial", 12), fg="white", bg="#101820")
last_update.pack(pady=15)

update_dashboard()
root.mainloop()
