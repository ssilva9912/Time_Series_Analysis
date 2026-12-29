# Live scorecard

How the forecasts from [Time_Series_Analysis](https://github.com/ssilva9912/Time_Series_Analysis) are doing. Each one was saved here before its outcome existed, and the commit times show when.

**Updated 29 December 2026, 14:00 UTC.** A small research project, not investment advice.

## Minute ranges

A good 95% range should catch the price about 95% of the time.

| Market | Forecast for | Scored | In 80% range | In 95% range | Verdict |
|---|---|---|---|---|---|
| Gold | this minute | 57 | 75.4% | 94.7% | too early to judge |
| Gold | 15 min later | 54 | 77.8% | 87.0% | too early to judge |
| Gold | 60 min later | 50 | 82.0% | 92.0% | too early to judge |
| US dollar index | this minute | 64 | 76.6% | 92.2% | too early to judge |
| US dollar index | 15 min later | 61 | 82.0% | 91.8% | too early to judge |
| US dollar index | 60 min later | 52 | 78.8% | 98.1% | too early to judge |
| Oil | this minute | 56 | 73.2% | 92.9% | too early to judge |
| Oil | 15 min later | 53 | 69.8% | 88.7% | too early to judge |
| Oil | 60 min later | 49 | 81.6% | 91.8% | too early to judge |

## Model competition

How much better (+) or worse (-) each rival's 95% ranges score than the main model's, on the same forecasts.

| Market | Rival | This minute | 15 min later | 60 min later |
|---|---|---|---|---|
| Gold | `garch-emp-1` | -1.3%, too early to judge | -6.8%, too early to judge | -7.7%, too early to judge |
| Gold | `garch-day-1` | +3.7%, too early to judge | +6.1%, too early to judge | -9.0%, too early to judge |
| Gold | `garch-news-1` | +3.7%, too early to judge | +6.1%, too early to judge | -9.0%, too early to judge |
| US dollar index | `garch-emp-1` | -1.9%, too early to judge | -1.8%, too early to judge | +2.0%, too early to judge |
| US dollar index | `garch-day-1` | -2.1%, too early to judge | +10.4%, too early to judge | +4.1%, too early to judge |
| US dollar index | `garch-news-1` | -2.1%, too early to judge | +10.4%, too early to judge | +4.1%, too early to judge |
| Oil | `garch-emp-1` | -0.6%, too early to judge | -0.9%, too early to judge | +3.7%, too early to judge |
| Oil | `garch-day-1` | +2.6%, too early to judge | +3.3%, too early to judge | +2.0%, too early to judge |
| Oil | `garch-news-1` | +2.6%, too early to judge | +3.3%, too early to judge | +2.0%, too early to judge |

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
