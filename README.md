# Option prices and a bitcoin volatility surface in C++20

Two parts. The [surface](#a-bitcoin-volatility-surface) turns a page of real quotes into one consistent set of volatilities. It rests on a small, header-only pricer for European options on a forward or futures price, using the Black (1976) model. Given a price instead of a volatility, it finds the volatility the price implies.

| Output | Meaning |
|---|---|
| Price | Value today of the call or put |
| Delta | Change in price when the forward moves by 1 |
| Vega | Change in price when volatility moves by 1.00. One vol point is a hundredth of it |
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

Each input line is: type, forward, strike, discount factor, years to expiry, then volatility or price. This prices a three-month bitcoin call:

~~~powershell
"call 95000 100000 0.99 0.25 0.6" | .\build\pricer.exe value
~~~

`pricer implied` takes a price in the last place. `pricer bench` measures speed. A line that cannot be priced returns the reason, and the rest still run.

## Speed

Median times on my laptop, an Intel i7-1370P with Windows 11:

| What is timed | Median |
|---|---:|
| Price, delta and vega | 222 ns |
| Implied volatility from a price | 2.4 µs |
| Fitting ten expiries twice, with and without the test strikes | 2.6 s |

## How it is checked

| Check | Why it is independent |
|---|---|
| Numerical integration of the payoff, in [Python](tests/test_reference.py) | Uses the definition of the price and none of the formulas in the C++ |
| Central differences for delta and vega | Uses only prices |
| Put-call parity and no-arbitrage limits | Must hold for any correct model |
| Price to volatility and back, across 168 contracts and 4 volatilities each | Closes the loop |
| Expiry, zero volatility, prices near 1e-20, invalid input | Where such code usually breaks |

## Two pricing decisions worth explaining

**Solve on the out-of-the-money side.** A deep in-the-money price is almost all intrinsic value, and the part that depends on volatility sits in its last digits. The call and put at one strike share that part, so the solver always works on the smaller option. It takes Newton steps on the logarithm of the price and falls back to bisection whenever a step leaves the known bracket.

**Compare with intrinsic value after discounting.** An early version divided the price by the discount factor first. For a call with forward 100, strike 90, discount 0.98 and price 9.80, which is exactly intrinsic value, that division left an error of about 2e-15. The solver turned it into a volatility of 1.4% when the answer is zero. The test now covers 1,197 such prices, each also moved by one unit in the last place.

## A bitcoin volatility surface

I took one snapshot of all 1,064 bitcoin options on Deribit at 03:11 UTC on 25 December 2026. The program kept 347 quotes and fitted one five-number curve (raw SVI) to each of ten expiries.

![Implied volatility against strike for ten expiries](reports/surface.png)

To see how well it predicts prices it was not shown, I also fitted each curve on every other strike and priced the strikes left out.

| | Quotes | Typical error, vol points | Model price inside bid and ask |
|---|---:|---:|---:|
| Used in the fit | 347 | 0.45 | 84% |
| Left out | 171 | 0.48 | 82% |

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
- The forward comes from the exchange. Calls and puts at the same strike imply one within 5 basis points of it for every expiry.
- Interest is taken as zero, because these options are priced and settled in bitcoin.
- For the pricer on its own, prices are in the currency of the forward, so convert bitcoin prices first. The surface does this itself.
- Deep in the money, a price rounded to the cent may not identify a volatility at all. That is a property of the price.

## Related projects

- [When is it worth waiting to trade bitcoin?](https://github.com/Celine9700/bitcoin-execution)
- [Can liquidity providers on Uniswap make money?](https://github.com/Celine9700/uniswap-liquidity-risk)
- [Why did the simpler crypto portfolio lose less?](https://github.com/Celine9700/crypto-portfolio-rebalancing)

[The paper](https://github.com/Celine9700/bitcoin-execution/blob/main/paper/paper.pdf) covers this work and the bitcoin execution studies.

I first built these in one repository, then split them. The commits here keep their original dates, so a few messages mention work that now lives in another project.

Celine Sana
