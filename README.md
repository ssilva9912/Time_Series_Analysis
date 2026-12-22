# Live scorecard

How the forecasts from [Time_Series_Analysis](https://github.com/ssilva9912/Time_Series_Analysis) are doing. Each one was saved here before its outcome existed, and the commit times show when.

**Updated 22 December 2026, 07:30 UTC.** A small research project, not investment advice.

## Minute ranges

A good 95% range should catch the price about 95% of the time.

| Market | Forecast for | Scored | In 80% range | In 95% range | Verdict |
|---|---|---|---|---|---|
| Gold | this minute | 12 | 75.0% | 100.0% | too early to judge |
| Gold | 15 min later | 11 | 63.6% | 72.7% | too early to judge |
| Gold | 60 min later | 9 | 77.8% | 100.0% | too early to judge |
| US dollar index | this minute | 12 | 66.7% | 83.3% | too early to judge |
| US dollar index | 15 min later | 11 | 81.8% | 81.8% | too early to judge |
| US dollar index | 60 min later | 9 | 88.9% | 88.9% | too early to judge |
| Oil | this minute | 11 | 81.8% | 81.8% | too early to judge |
| Oil | 15 min later | 10 | 50.0% | 90.0% | too early to judge |
| Oil | 60 min later | 8 | 75.0% | 100.0% | too early to judge |

## Model competition

How much better (+) or worse (-) each rival's 95% ranges score than the main model's, on the same forecasts.

| Market | Rival | This minute | 15 min later | 60 min later |
|---|---|---|---|---|
| Gold | `garch-emp-1` | +0.4%, too early to judge | -11.4%, too early to judge | -0.7%, too early to judge |
| Gold | `garch-day-1` | -7.7%, too early to judge | +16.1%, too early to judge | -5.1%, too early to judge |
| Gold | `garch-news-1` | -7.7%, too early to judge | +16.1%, too early to judge | -5.1%, too early to judge |
| US dollar index | `garch-emp-1` | +0.4%, too early to judge | -4.0%, too early to judge | +1.3%, too early to judge |
| US dollar index | `garch-day-1` | +0.6%, too early to judge | +23.9%, too early to judge | +14.7%, too early to judge |
| US dollar index | `garch-news-1` | +0.6%, too early to judge | +23.9%, too early to judge | +14.7%, too early to judge |
| Oil | `garch-emp-1` | +6.3%, too early to judge | +2.7%, too early to judge | +4.7%, too early to judge |
| Oil | `garch-day-1` | +20.2%, too early to judge | +22.5%, too early to judge | -6.3%, too early to judge |
| Oil | `garch-news-1` | +20.2%, too early to judge | +22.5%, too early to judge | -6.3%, too early to judge |

## Next daily close

| Market | Days scored | In 95% range | Worst day, fixed size | Worst day, sized by the range |
|---|---|---|---|---|
| Gold | 0 | - | - | - |
| US dollar index | 0 | - | - | - |
| Oil | 0 | - | - | - |

The last two columns are a paper test, with no money involved: holding one unit every day, against holding less when the range is wide and more when it is narrow. Costs are left out. It takes months of days to mean anything.

## Files

`*_forecasts.csv` and `*_daily.csv` hold the forecasts, and `*_outcomes.csv` the price at each target minute (0 if nothing traded). [How it works](https://github.com/ssilva9912/Time_Series_Analysis/blob/main/live/README.md)
