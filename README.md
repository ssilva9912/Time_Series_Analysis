# Live scorecard

How the forecasts from [Time_Series_Analysis](https://github.com/ssilva9912/Time_Series_Analysis) are doing. Each one was saved here before its outcome existed, and the commit times show when.

**Updated 29 December 2026, 05:15 UTC.** A small research project, not investment advice.

## Minute ranges

A good 95% range should catch the price about 95% of the time.

| Market | Forecast for | Scored | In 80% range | In 95% range | Verdict |
|---|---|---|---|---|---|
| Gold | this minute | 53 | 77.4% | 94.3% | too early to judge |
| Gold | 15 min later | 50 | 76.0% | 86.0% | too early to judge |
| Gold | 60 min later | 46 | 84.8% | 91.3% | too early to judge |
| US dollar index | this minute | 60 | 76.7% | 91.7% | too early to judge |
| US dollar index | 15 min later | 57 | 82.5% | 91.2% | too early to judge |
| US dollar index | 60 min later | 48 | 77.1% | 97.9% | too early to judge |
| Oil | this minute | 52 | 71.2% | 92.3% | too early to judge |
| Oil | 15 min later | 49 | 69.4% | 87.8% | too early to judge |
| Oil | 60 min later | 45 | 80.0% | 91.1% | too early to judge |

## Model competition

How much better (+) or worse (-) each rival's 95% ranges score than the main model's, on the same forecasts.

| Market | Rival | This minute | 15 min later | 60 min later |
|---|---|---|---|---|
| Gold | `garch-emp-1` | -1.6%, too early to judge | -7.3%, too early to judge | -8.5%, too early to judge |
| Gold | `garch-day-1` | +4.6%, too early to judge | +7.2%, too early to judge | -9.8%, too early to judge |
| Gold | `garch-news-1` | +4.6%, too early to judge | +7.2%, too early to judge | -9.8%, too early to judge |
| US dollar index | `garch-emp-1` | -1.8%, too early to judge | -1.7%, too early to judge | +1.6%, too early to judge |
| US dollar index | `garch-day-1` | -1.4%, too early to judge | +11.6%, too early to judge | +4.7%, too early to judge |
| US dollar index | `garch-news-1` | -1.4%, too early to judge | +11.6%, too early to judge | +4.7%, too early to judge |
| Oil | `garch-emp-1` | -0.1%, too early to judge | -0.4%, too early to judge | +4.7%, too early to judge |
| Oil | `garch-day-1` | +3.0%, too early to judge | +3.0%, too early to judge | +1.9%, too early to judge |
| Oil | `garch-news-1` | +3.0%, too early to judge | +3.0%, too early to judge | +1.9%, too early to judge |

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
