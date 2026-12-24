# Live scorecard

How the forecasts from [Time_Series_Analysis](https://github.com/ssilva9912/Time_Series_Analysis) are doing. Each one was saved here before its outcome existed, and the commit times show when.

**Updated 24 December 2026, 18:15 UTC.** A small research project, not investment advice.

## Minute ranges

A good 95% range should catch the price about 95% of the time.

| Market | Forecast for | Scored | In 80% range | In 95% range | Verdict |
|---|---|---|---|---|---|
| Gold | this minute | 42 | 71.4% | 92.9% | too early to judge |
| Gold | 15 min later | 40 | 70.0% | 82.5% | too early to judge |
| Gold | 60 min later | 37 | 81.1% | 89.2% | too early to judge |
| US dollar index | this minute | 45 | 75.6% | 91.1% | too early to judge |
| US dollar index | 15 min later | 44 | 81.8% | 88.6% | too early to judge |
| US dollar index | 60 min later | 40 | 80.0% | 97.5% | too early to judge |
| Oil | this minute | 41 | 73.2% | 92.7% | too early to judge |
| Oil | 15 min later | 39 | 64.1% | 84.6% | too early to judge |
| Oil | 60 min later | 36 | 75.0% | 88.9% | too early to judge |

## Model competition

How much better (+) or worse (-) each rival's 95% ranges score than the main model's, on the same forecasts.

| Market | Rival | This minute | 15 min later | 60 min later |
|---|---|---|---|---|
| Gold | `garch-emp-1` | -2.7%, too early to judge | -9.4%, too early to judge | -10.6%, too early to judge |
| Gold | `garch-day-1` | +3.7%, too early to judge | +6.9%, too early to judge | -13.1%, too early to judge |
| Gold | `garch-news-1` | +3.7%, too early to judge | +6.9%, too early to judge | -13.1%, too early to judge |
| US dollar index | `garch-emp-1` | -2.0%, too early to judge | -1.7%, too early to judge | -0.3%, too early to judge |
| US dollar index | `garch-day-1` | -1.2%, too early to judge | +12.6%, too early to judge | +3.6%, too early to judge |
| US dollar index | `garch-news-1` | -1.2%, too early to judge | +12.6%, too early to judge | +3.6%, too early to judge |
| Oil | `garch-emp-1` | +0.1%, too early to judge | +1.3%, too early to judge | +8.0%, too early to judge |
| Oil | `garch-day-1` | +5.4%, too early to judge | +8.2%, too early to judge | +1.3%, too early to judge |
| Oil | `garch-news-1` | +5.4%, too early to judge | +8.2%, too early to judge | +1.3%, too early to judge |

## Next daily close

| Market | Days scored | In 95% range | Worst day, fixed size | Worst day, sized by the range |
|---|---|---|---|---|
| Gold | 2 | 2 of 2 | -0.8% | -0.5% |
| US dollar index | 1 | 1 of 1 | -0.0% | -0.0% |
| Oil | 2 | 2 of 2 | -3.6% | -4.2% |

The last two columns are a paper test, with no money involved: holding one unit every day, against holding less when the range is wide and more when it is narrow. Costs are left out. It takes months of days to mean anything.

Gold and oil ranges include the volatility implied by options prices.

## Files

`*_forecasts.csv` and `*_daily.csv` hold the forecasts, and `*_outcomes.csv` the price at each target minute (0 if nothing traded). [How it works](https://github.com/ssilva9912/Time_Series_Analysis/blob/main/live/README.md)
