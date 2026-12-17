# tsa: live prices and per-minute forecasts

Windows, C11. See [the overview](../docs/OVERVIEW.md) for the design and results.

## Build

Needs the Visual Studio Build Tools with the C++ workload. From the repository root:

```
live\build.bat
```

This builds `live\build\tsa.exe` and runs the offline tests.

## Use

```
live\build\tsa.exe                          dashboard: gold, dollar index, oil
live\build\tsa.exe AAPL MSFT ^GSPC          dashboard for other Yahoo tickers
live\build\tsa.exe watch GC=F               live table in the terminal
live\build\tsa.exe once GC=F                print the table once and exit
live\build\tsa.exe record GC=F              save new minute bars and exit
live\build\tsa.exe log GC=F                  write down one set of forecasts and exit
live\build\tsa.exe score GC=F                check logged forecasts against what happened
live\build\tsa.exe backtest GC=F            walk-forward test on recorded bars plus the last 7 days
live\build\tsa.exe bench GC=F               measure latency
```

The dashboard opens at `http://127.0.0.1:8710/` and stops with Ctrl+C in the terminal. In `cmd`, quote tickers that start with `^`. Run `tsa.exe --help` for the options.

## Record every minute bar

`tsa record` saves open, high, low, close and volume to `live\data\<ticker>_1m.csv`. Times are the start of each minute in UTC seconds. Yahoo keeps 7 days, and each run fills in whatever earlier runs missed, so once a day is enough.

## Keep a track record

`tsa log` saves forecasts for the current minute, 15 minutes later and 60 minutes later to `live\data\<ticker>_forecasts.csv`, before their outcomes exist. It writes at most one set per quarter hour, so extra runs cannot tilt the record. `tsa score` and the dashboard work out the results from that file.

- A set includes a fixed-width range for comparison and the model's name (`garch-t-1`).
- If no trade happened in the target minute, the forecast is counted as "no price" and not scored.
- A verdict needs about 100 independent forecasts. Forecasts that overlap in time count as fewer.
- There are gaps when the PC is off, and they cannot be filled in later.
- The file is on your PC, so others have to trust that it was not edited. Publishing it regularly would fix that.

## Schedule both

This saves bars once a day and logs forecasts every 15 minutes, with no window. First keep the repository in a permanent folder, because the jobs point at that copy:

```
powershell -ExecutionPolicy Bypass -File live\schedule.ps1
powershell -ExecutionPolicy Bypass -File live\schedule.ps1 -Symbols "GC=F,AAPL" -At 18:00
powershell -ExecutionPolicy Bypass -File live\schedule.ps1 -Remove
```

Messages go to `live\data\tsa.log`.

About the saved bars:

- Bars are saved 20 minutes after they close, once the delayed feed has settled.
- Saved bars are never changed. A note is printed if Yahoo's closes later differ, which can happen when a futures contract rolls over.
- A damaged file is reported and left alone.
- `live\data` is not committed to Git.

## Reading the terminal table

- **DELAY** is the age of the quote.
- The first forecast is for the close of the current minute, the second for 15 minutes later.
- **P(up)** compares the forecast with the last completed bar. It is close to a coin flip.
- "Market closed" means the last bar is more than 30 minutes old, so no forecast is made.

## Limits

- Yahoo's feed is unofficial, can change or rate-limit, and serves only 7 days of minute bars.
- Ranges more than one minute ahead treat the summed return as Student-t, which is an approximation. The backtest checks it.

This is a research tool, not investment advice.
