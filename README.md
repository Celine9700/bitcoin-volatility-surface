> **Git practice** · This branch uses fictional dates from January 2025 through December 2026. The work was recorded on December 24 and 25, 2026. [See the actual project history](https://github.com/Celine9700/bitcoin-volatility-surface/commits/main/).

# Option prices and a bitcoin volatility surface in C++20

The [Black-76 pricer](cpp/black76.hpp) works in both directions. Give it a volatility and it prices a European call or put on a forward or futures contract. Give it the market price and it finds the implied volatility. The [bitcoin volatility surface](#a-bitcoin-volatility-surface) shows how that number varies with the option's strike price and expiry date.

| Output | Meaning |
|---|---|
| Price | Value today of the call or put |
| Delta | Change in price when the forward moves by 1 |
| Vega | Multiply by 0.01 to estimate the price change when volatility rises by one percentage point, say from 60% to 61% |
| Implied volatility | The volatility that gives back a quoted price |

## Use it

You need Python 3.13, CMake, Ninja and g++ with C++20 support.

~~~powershell
python -m pip install -r requirements.txt
cmake -S . -B build -DCMAKE_CXX_COMPILER=g++ -G Ninja
cmake --build build
ctest --test-dir build
python -m pytest -q
~~~

For this three-month bitcoin call, the forward price is $95,000, the strike is $100,000 and the discount factor is 0.99. Enter the time in years (`0.25`) and annual volatility as a decimal (`0.6` for 60%).

~~~powershell
"call 95000 100000 0.99 0.25 0.6" | .\build\pricer.exe value
~~~

The three numbers you get back are the price ($9,200.71), delta (0.487) and vega (18,756), rounded here. To work backwards, replace `0.6` with `9200.71` and run `pricer.exe implied`. You should get about 0.60.

`pricer bench` measures speed. A line that cannot be priced returns the reason, and the rest still run.

## Speed

Median times on my laptop, an Intel i7-1370P with Windows 11:

| What is timed | Median |
|---|---:|
| Pricing one option (the benchmark uses only the price) | 222 ns |
| Implied volatility from a price | 2.4 µs |
| Fitting ten expiries twice, with and without the test strikes | 2.6 s |

## How it is checked

| Check | What it tests |
|---|---|
| Numerical integration of the payoff, in [Python](tests/test_reference.py) | Uses the definition of the price and none of the formulas in the C++ |
| Central differences for delta and vega | Uses only prices |
| Put-call parity and no-arbitrage limits | Must hold for any correct model |
| 168 contracts at 4 volatilities each | Where the price still responds to volatility, the solver must recover the input and reproduce the price |
| Expiry, zero volatility, prices near 1e-20, invalid input | Where such code usually breaks |

## Two pricing decisions worth explaining

**Solve on the out-of-the-money side.** A deep in-the-money price is almost all intrinsic value, and the part that depends on volatility sits in its last digits. The call and put at one strike share that part, so the solver always works on the smaller option. It takes Newton steps on the logarithm of the price and falls back to bisection whenever a step leaves the known bracket.

**Check the price floor before dividing.** For a call with a forward of 100 and a strike of 90, the lowest possible price at a discount factor of 0.98 is `(100 - 90) × 0.98 = 9.80`. Dividing 9.80 by 0.98 first left a tiny rounding error. The solver read that as 1.4% volatility. Comparing the price directly with the discounted floor gives the correct answer of zero. The test checks 399 put prices at the floor and the nearest representable number on either side, for 1,197 cases.

## A bitcoin volatility surface

I took one snapshot of all 1,064 bitcoin options on Deribit at 03:11 UTC on 25 December 2026. The program kept 347 quotes and fitted one five-number curve (raw SVI) to each of ten expiries.

![Implied volatility against strike for ten expiries](reports/surface.png)

I fitted the curves twice. The first fit used all 347 quotes. For the second, I sorted the strikes at each expiry and used every other one, 176 quotes in total. At 141 of the 171 strikes I left out, the model price fell between the quoted bid and ask. Both fits use the same snapshot.

| | Quotes scored | Root mean square error, vol points | Model price between bid and ask |
|---|---:|---:|---:|
| All quotes in the first fit | 347 | 0.45 | 84% |
| Strikes left out of the second fit | 171 | 0.48 | 82% |

The [report](reports/surface.json) has every expiry. February and March 2027 fit worst: only 67% and 50% of their left-out strikes land inside the spread.

**Which quotes count.** Each strike is used once, through the option without intrinsic value. That drops 509 quotes. The filter also removes 96 with a missing side, 61 wider than a quarter of their price, 24 within two days of expiry, 20 cheaper than five price steps and 7 at extreme strikes.

**Arbitrage.** Neither the raw quotes nor the fitted curves offered a riskless trade under these checks:

| Check | What would fail it |
|---|---|
| Raw quotes, 942 pairs and 916 triples of neighbouring strikes | Buying at the ask and selling at the bid locks in a profit |
| Each curve | A negative probability at some final price (a butterfly) |
| Neighbouring expiries | Less total variance at the later date (a calendar) |
| Wings | Variance rising faster than prices allow, a slope above 2 |

The curves are checked at 601 strikes, from about 22% to 450% of the forward. A finer violation between those points, or beyond them, would be missed.

**What the first version got wrong.** I fitted from the nearest expiry outwards, holding each curve above the one before. An option with two weeks left is only quoted near today's price, so its curve is a guess at far strikes. That guess pushed up the March curve, which has real quotes there. Its error on left-out strikes was 1.1 vol points. Fitting from the last expiry inwards makes the guess give way instead, and the error fell to 0.7. Across all expiries it fell from 0.81 to 0.48. I found this on the same snapshot reported here, so the improvement still needs a second day to confirm it.

~~~powershell
python deribit.py fetch
python deribit.py fit cache/<the file it names>
python deribit.py plot
~~~

`fetch` reads public market data and needs no account. The snapshot stays on my machine, and the report records its SHA-256. A new fetch gives new quotes, so the numbers above can't be reproduced from the exchange later. The tests use invented quotes and run offline.

## Limits

- European exercise only.
- One snapshot. It says nothing about how the surface moves.
- The forward comes from the exchange. I checked it against pairs of calls and puts with strikes within 10% of that forward. At each expiry, the median forward implied by those pairs was within 5 basis points (0.05%) of the exchange value.
- Interest is taken as zero, because these options are priced and settled in bitcoin.
- For the pricer on its own, prices are in the currency of the forward, so convert bitcoin prices first. The surface does this itself.
- Deep in the money, a price rounded to the cent may not identify a volatility at all. That is a property of the price.

## License

Copyright 2026 Celine Sana. The [Apache License 2.0](LICENSE) covers the original source code, tests and build scripts, subject to the exclusions below. See [NOTICE](NOTICE) for attribution.

The Apache license excludes research optimizers, manuscripts, documentation, reports, figures, data and third-party code. Third-party materials remain subject to their own terms.

## Related projects

- [When is it worth waiting to trade bitcoin?](https://github.com/Celine9700/bitcoin-execution)
- [Can liquidity providers on Uniswap make money?](https://github.com/Celine9700/uniswap-liquidity-risk)
- [Why did the simpler crypto portfolio lose less?](https://github.com/Celine9700/crypto-portfolio-rebalancing)

I first built these projects in one repository, then split them. The commits on the main branch keep their original dates.

Celine Sana
