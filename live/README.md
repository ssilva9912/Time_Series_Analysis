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
live\build\tsa.exe outlook GC=F             range for the next daily close, and the next scheduled release
live\build\tsa.exe backtest GC=F            walk-forward test on recorded bars plus the last 7 days
live\build\tsa.exe bench GC=F               measure latency
```

The dashboard opens at `http://127.0.0.1:8710/` and stops with Ctrl+C in the terminal. In `cmd`, quote tickers that start with `^`. Run `tsa.exe --help` for the options.

## Record every minute bar

`tsa record` saves open, high, low, close and volume to `live\data\<ticker>_1m.csv`. Times are the start of each minute in UTC seconds. Yahoo keeps 7 days, and each run fills in whatever earlier runs missed, so once a day is enough.

## Keep a track record

`tsa log` saves forecasts for the current minute, 15 minutes later and 60 minutes later to `live\data\<ticker>_forecasts.csv`, before their outcomes exist. It writes at most one set per quarter hour, so extra runs cannot tilt the record. `tsa score` and the dashboard work out the results from that file.

- A set holds the main model's forecasts (`garch-t-1`), its rivals' (below), and a fixed-width range for comparison.
- If no trade happened in the target minute, the forecast is counted as "no price" and not scored.
- A verdict needs about 100 independent forecasts. Forecasts that overlap in time count as fewer.
- There are gaps when the PC is off, and they cannot be filled in later.
- The file is on your PC, so others have to trust that it was not edited. The copy logged by GitHub (below) does not need that trust.

## Model competition

Three rivals log forecasts at the same moments as the main model. `tsa score` and the dashboard compare each one with it.

| Model | What it adds |
|---|---|
| `garch-emp-1` | Takes its range widths from the model's own recent misses |
| `garch-day-1` | Knows that some hours of the day are busier, from two years of hourly bars |
| `garch-news-1` | `garch-day-1`, plus extra width when a Fed decision, jobs report or CPI release falls in the window |

A rival is called better or worse only after about 100 independent forecasts, and only if the gap is clear (t above 2.8, stricter than usual because nine comparisons are watched at once). Nothing switches automatically.

## Next daily close

`tsa outlook` and the dashboard give a 95% range for the next daily close. For gold and oil it averages GARCH-t with the volatility implied by options prices (`^GVZ` and `^OVX`). No free index was found to help for other tickers, so they use past prices only. The dashboard also turns the range into a position size from a loss you choose.

## Scheduled releases

Release dates are in `src\events.inc` and run to the end of 2027. Check them now and then, because agencies move them, and rebuild after editing.

## Alerts

`tsa log --notify` shows a Windows notification when a price ends up at least twice as far from its forecast as the edge of the 95% range. It speaks once per move and keeps a list in `live\data\<ticker>_alerts.csv`. It relies on delayed prices and the 15-minute schedule, so it can come 10 to 25 minutes after the move.

## Logging on GitHub

`.github/workflows/track-record.yml` logs forecasts every 15 minutes on GitHub's computers, at no cost for a public repository, and saves them to the `track-record` branch. The commit times show when each forecast was made. GitHub skips many scheduled starts, so each run keeps logging for up to five hours and another waits to take over. Runs stop early when the markets are closed, and replaced waiting runs show as cancelled, which is normal. Some gaps are still possible. GitHub pauses schedules in repositories with no activity for 60 days. To score that record, with the branch checked out in a folder called `record`:

```
live\build\tsa.exe score --data record
```

Yahoo keeps 7 days of minute prices, so older forecasts need saved bars to be scored. Copy the `_1m.csv` files from `live\data` into that folder.

## Schedule both

This saves bars once a day and logs forecasts every 15 minutes, with no window. First keep the repository in a permanent folder, because the jobs point at that copy:

```
powershell -ExecutionPolicy Bypass -File live\schedule.ps1
powershell -ExecutionPolicy Bypass -File live\schedule.ps1 -Symbols "GC=F,AAPL" -At 18:00
powershell -ExecutionPolicy Bypass -File live\schedule.ps1 -NoAlerts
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
