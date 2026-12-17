"""Summarise the logged sensor data and draw the charts used in the README.

Usage:
    python analysis/analyze.py [data/sensor_data_clean.csv] [docs]

The CSV is the logger's format. Lines such as "Outdoor Reading" or
"Indoor Reading" in the Timestamp column mark where a new placement starts;
every row after one belongs to that placement.
"""

import sys
from pathlib import Path

import matplotlib

matplotlib.use("Agg")
import matplotlib.dates as mdates  # noqa: E402
import matplotlib.pyplot as plt  # noqa: E402
import pandas as pd  # noqa: E402

BLUE, ORANGE = "#257de0", "#f47230"           # categorical slots 1 and 2
INK, INK2, GRID, SHADE = "#191919", "#666666", "#e6e6e6", "#f3f3f3"

COLUMNS = ["co", "co2", "pm1", "pm25", "pm10", "temp", "rh"]


def load(path):
    rows, placement = [], "Unlabelled"
    with open(path, encoding="utf-8") as f:
        next(f)                                   # header
        for line in f:
            parts = line.strip().split(",")
            if not parts[0]:
                continue
            if parts[0].endswith("Reading"):
                placement = parts[0].replace(" Reading", "")
                continue
            try:
                values = [float(v) if v else float("nan") for v in parts[1:8]]
            except ValueError:
                continue
            rows.append([parts[0], placement] + values)
    df = pd.DataFrame(rows, columns=["ts", "placement"] + COLUMNS)
    df["ts"] = pd.to_datetime(df["ts"])
    return df.set_index("ts")


def style(ax, ylabel):
    ax.set_ylabel(ylabel, color=INK2, fontsize=9)
    ax.grid(axis="y", color=GRID, linewidth=0.8)
    ax.set_axisbelow(True)
    for side in ("top", "right"):
        ax.spines[side].set_visible(False)
    for side in ("left", "bottom"):
        ax.spines[side].set_color("#bbbbbb")
    ax.tick_params(colors=INK2, labelsize=8)


def timeseries(df, out):
    # Break the line at gaps so a missing hour is not drawn as a ramp.
    d = df[COLUMNS].resample("5min").mean()
    fig, axes = plt.subplots(4, 1, figsize=(11, 9), sharex=True)
    panels = [
        ("Particulates (µg/m³)", [("pm10", "PM10", ORANGE), ("pm25", "PM2.5", BLUE)]),
        ("CO₂ (ppm)", [("co2", "CO₂", BLUE)]),
        ("Temperature (°C)", [("temp", "Temperature", BLUE)]),
        ("Humidity (%RH)", [("rh", "Humidity", BLUE)]),
    ]
    outdoor = df[df.placement == "Outdoor"]
    for ax, (label, series) in zip(axes, panels):
        if len(outdoor):
            ax.axvspan(outdoor.index.min(), outdoor.index.max(), color=SHADE, zorder=0)
        for col, name, color in series:
            ax.plot(d.index, d[col], color=color, linewidth=1.4, label=name)
        style(ax, label)
        if len(series) > 1:
            ax.legend(frameon=False, fontsize=8, loc="upper right", labelcolor=INK)
    if len(outdoor):
        axes[0].text(outdoor.index.min(), axes[0].get_ylim()[1], " outdoor",
                     va="top", fontsize=8, color=INK2)
        axes[0].text(outdoor.index.max(), axes[0].get_ylim()[1], " indoor →",
                     va="top", fontsize=8, color=INK2)
    axes[-1].xaxis.set_major_locator(mdates.DayLocator())
    axes[-1].xaxis.set_major_formatter(mdates.DateFormatter("%a %d %b"))
    fig.suptitle("ESP32 environment monitor: 8 days of 1-minute readings (5-min means)",
                 color=INK, fontsize=12, x=0.01, ha="left")
    fig.tight_layout()
    fig.savefig(out / "timeseries.png", dpi=130, facecolor="white")
    plt.close(fig)


def daily_profile(df, out):
    indoor = df[df.placement == "Indoor"]
    sunday = indoor.index.dayofweek == 6
    groups = [("Mon–Sat", indoor[~sunday], BLUE), ("Sunday", indoor[sunday], ORANGE)]
    fig, axes = plt.subplots(1, 2, figsize=(11, 3.8))
    for ax, (col, label) in zip(axes, [("pm25", "PM2.5 (µg/m³)"), ("co2", "CO₂ (ppm)")]):
        for name, g, color in groups:
            if len(g):
                h = g.groupby(g.index.hour)[col].mean()
                ax.plot(h.index, h.values, color=color, linewidth=2, marker="o",
                        markersize=4, label=name)
        style(ax, label)
        ax.set_xticks(range(0, 24, 3))
        ax.set_xlabel("Hour of day", color=INK2, fontsize=9)
        ax.legend(frameon=False, fontsize=8, labelcolor=INK)
    fig.suptitle("Indoor average by hour of day", color=INK, fontsize=12, x=0.01, ha="left")
    fig.tight_layout()
    fig.savefig(out / "daily-profile.png", dpi=130, facecolor="white")
    plt.close(fig)


def summary(df):
    print(f"Readings: {len(df)}  from {df.index.min()} to {df.index.max()}")
    gaps = df.index.to_series().diff()
    for ts, gap in gaps[gaps > pd.Timedelta(minutes=3)].items():
        print(f"Gap of {gap} ending at {ts}")
    print(df.groupby("placement")[COLUMNS].agg(["mean", "median", "max"]).round(2).T.to_string())
    for col in ("pm25", "pm10", "co2"):
        print(f"Peak {col}: {df[col].max():g} at {df[col].idxmax()}")
    print("Minutes with PM2.5 > 60 µg/m³:", int((df.pm25 > 60).sum()))
    print("Minutes with CO₂ > 1000 ppm:", int((df.co2 > 1000).sum()))


if __name__ == "__main__":
    root = Path(__file__).resolve().parent.parent
    csv_path = Path(sys.argv[1]) if len(sys.argv) > 1 else root / "data" / "sensor_data_clean.csv"
    out_dir = Path(sys.argv[2]) if len(sys.argv) > 2 else root / "docs"
    out_dir.mkdir(exist_ok=True)
    data = load(csv_path)
    summary(data)
    timeseries(data, out_dir)
    daily_profile(data, out_dir)
