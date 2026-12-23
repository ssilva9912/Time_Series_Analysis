# Live scorecard

How the forecasts from [Time_Series_Analysis](https://github.com/ssilva9912/Time_Series_Analysis) are doing. Each one was saved here before its outcome existed, and the commit times show when.

**Updated 23 December 2026, 17:00 UTC.** A small research project, not investment advice.

## Minute ranges

A good 95% range should catch the price about 95% of the time.

| Market | Forecast for | Scored | In 80% range | In 95% range | Verdict |
|---|---|---|---|---|---|
| Gold | this minute | 33 | 72.7% | 93.9% | too early to judge |
| Gold | 15 min later | 32 | 71.9% | 84.4% | too early to judge |
| Gold | 60 min later | 27 | 92.6% | 100.0% | too early to judge |
| US dollar index | this minute | 33 | 69.7% | 87.9% | too early to judge |
| US dollar index | 15 min later | 32 | 78.1% | 84.4% | too early to judge |
| US dollar index | 60 min later | 30 | 76.7% | 96.7% | too early to judge |
| Oil | this minute | 32 | 78.1% | 90.6% | too early to judge |
| Oil | 15 min later | 31 | 64.5% | 87.1% | too early to judge |
| Oil | 60 min later | 26 | 65.4% | 84.6% | too early to judge |

## Model competition

How much better (+) or worse (-) each rival's 95% ranges score than the main model's, on the same forecasts.

| Market | Rival | This minute | 15 min later | 60 min later |
|---|---|---|---|---|
| Gold | `garch-emp-1` | -2.0%, too early to judge | -8.2%, too early to judge | +1.2%, too early to judge |
| Gold | `garch-day-1` | +4.1%, too early to judge | +4.7%, too early to judge | -5.5%, too early to judge |
| Gold | `garch-news-1` | +4.1%, too early to judge | +4.7%, too early to judge | -5.5%, too early to judge |
| US dollar index | `garch-emp-1` | -2.5%, too early to judge | -2.7%, too early to judge | -1.8%, too early to judge |
| US dollar index | `garch-day-1` | -0.2%, too early to judge | +15.3%, too early to judge | +3.2%, too early to judge |
| US dollar index | `garch-news-1` | -0.2%, too early to judge | +15.3%, too early to judge | +3.2%, too early to judge |
| Oil | `garch-emp-1` | +1.0%, too early to judge | -1.8%, too early to judge | +12.0%, too early to judge |
| Oil | `garch-day-1` | +7.1%, too early to judge | +8.7%, too early to judge | +1.1%, too early to judge |
| Oil | `garch-news-1` | +7.1%, too early to judge | +8.7%, too early to judge | +1.1%, too early to judge |

## Next daily close

| Market | Days scored | In 95% range | Worst day, fixed size | Worst day, sized by the range |
|---|---|---|---|---|
| Gold | 1 | 1 of 1 | -0.8% | -0.5% |
| US dollar index | 0 | - | - | - |
| Oil | 1 | 1 of 1 | 0.0% | 0.0% |

The last two columns are a paper test, with no money involved: holding one unit every day, against holding less when the range is wide and more when it is narrow. Costs are left out. It takes months of days to mean anything.

Gold and oil ranges include the volatility implied by options prices.

## Files

`*_forecasts.csv` and `*_daily.csv` hold the forecasts, and `*_outcomes.csv` the price at each target minute (0 if nothing traded). [How it works](https://github.com/ssilva9912/Time_Series_Analysis/blob/main/live/README.md)
