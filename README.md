# Live scorecard

How the forecasts from [Time_Series_Analysis](https://github.com/ssilva9912/Time_Series_Analysis) are doing. Each one was saved here before its outcome existed, and the commit times show when.

**Updated 30 December 2026, 11:15 UTC.** A small research project, not investment advice.

## Minute ranges

A good 95% range should catch the price about 95% of the time.

| Market | Forecast for | Scored | In 80% range | In 95% range | Verdict |
|---|---|---|---|---|---|
| Gold | this minute | 69 | 78.3% | 95.7% | too early to judge |
| Gold | 15 min later | 65 | 78.5% | 89.2% | too early to judge |
| Gold | 60 min later | 58 | 81.0% | 93.1% | too early to judge |
| US dollar index | this minute | 76 | 78.9% | 93.4% | too early to judge |
| US dollar index | 15 min later | 73 | 82.2% | 91.8% | too early to judge |
| US dollar index | 60 min later | 64 | 76.6% | 98.4% | too early to judge |
| Oil | this minute | 68 | 73.5% | 92.6% | too early to judge |
| Oil | 15 min later | 64 | 73.4% | 89.1% | too early to judge |
| Oil | 60 min later | 57 | 80.7% | 93.0% | too early to judge |

## Model competition

How much better (+) or worse (-) each rival's 95% ranges score than the main model's, on the same forecasts.

| Market | Rival | This minute | 15 min later | 60 min later |
|---|---|---|---|---|
| Gold | `garch-emp-1` | -0.8%, too early to judge | -5.6%, too early to judge | -6.4%, too early to judge |
| Gold | `garch-day-1` | +3.5%, too early to judge | +5.7%, too early to judge | -8.3%, too early to judge |
| Gold | `garch-news-1` | +3.5%, too early to judge | +5.7%, too early to judge | -8.3%, too early to judge |
| US dollar index | `garch-emp-1` | -2.4%, too early to judge | -1.4%, too early to judge | +3.0%, too early to judge |
| US dollar index | `garch-day-1` | -2.2%, too early to judge | +8.9%, too early to judge | +2.7%, too early to judge |
| US dollar index | `garch-news-1` | -2.2%, too early to judge | +8.9%, too early to judge | +2.7%, too early to judge |
| Oil | `garch-emp-1` | -0.4%, too early to judge | -1.7%, too early to judge | +1.5%, too early to judge |
| Oil | `garch-day-1` | +1.6%, too early to judge | +2.8%, too early to judge | +1.3%, too early to judge |
| Oil | `garch-news-1` | +1.6%, too early to judge | +2.8%, too early to judge | +1.3%, too early to judge |

## Next daily close

| Market | Days scored | In 95% range | Worst day, fixed size | Worst day, sized by the range |
|---|---|---|---|---|
| Gold | 3 | 3 of 3 | -1.1% | -0.7% |
| US dollar index | 2 | 2 of 2 | -0.0% | -0.0% |
| Oil | 3 | 3 of 3 | -3.6% | -4.2% |

| Market | Rival | In 95% range | Against the current model |
|---|---|---|---|
| US dollar index | `har-blend-d-1` | - | not scored yet |
| Oil | `har-options-d-1` | - | not scored yet |

These rivals add each day's high and low. On past data they were only 1% to 2% better, and a gain that small would take ten years or more to show here. This record mainly checks that they behave.

The worst-day columns are a paper test, with no money involved: holding one unit every day, against holding less when the range is wide and more when it is narrow. Costs are left out. It takes months of days to mean anything.

Gold and oil ranges include the volatility implied by options prices.

## Files

`*_forecasts.csv` and `*_daily.csv` hold the forecasts, and `*_outcomes.csv` the price at each target minute (0 if nothing traded). [How it works](https://github.com/ssilva9912/Time_Series_Analysis/blob/main/live/README.md)
