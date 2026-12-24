# Option prices, sensitivities and implied volatility in C++20

A small, header-only pricer for European options on a forward or futures price, using the Black (1976) model. Given a price instead of a volatility, it finds the volatility the price implies.

| Output | Meaning |
|---|---|
| Price | Value today of the call or put |
| Delta | Change in price when the forward moves by 1 |
| Vega | Change in price when volatility moves by 1.00. One vol point is a hundredth of it |
| Implied volatility | The volatility that gives back a quoted price |

## Use it

~~~powershell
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

## How it is checked

| Check | Why it is independent |
|---|---|
| Numerical integration of the payoff, in [Python](tests/test_reference.py) | Uses the definition of the price and none of the formulas in the C++ |
| Central differences for delta and vega | Uses only prices |
| Put-call parity and no-arbitrage limits | Must hold for any correct model |
| Price to volatility and back, across 168 contracts and 4 volatilities each | Closes the loop |
| Expiry, zero volatility, prices near 1e-20, invalid input | Where such code usually breaks |

## Two decisions worth explaining

**Solve on the out-of-the-money side.** A deep in-the-money price is almost all intrinsic value, and the part that depends on volatility sits in its last digits. The call and put at one strike share that part, so the solver always works on the smaller option. It takes Newton steps on the logarithm of the price and falls back to bisection whenever a step leaves the known bracket.

**Compare with intrinsic value after discounting.** An early version divided the price by the discount factor first. For a call with forward 100, strike 90, discount 0.98 and price 9.80, which is exactly intrinsic value, that division left an error of about 2e-15. The solver turned it into a volatility of 1.4% when the answer is zero. The test now covers 1,197 such prices, each also moved by one unit in the last place.

## Limits

- European exercise and one flat volatility per option. No smile, no early exercise.
- Discount factors are inputs. There is no rate curve.
- Bitcoin options on some venues are settled in bitcoin. Prices here are in the currency of the forward, so convert first.
- Deep in the money, a price rounded to the cent may not identify a volatility at all. That is a property of the price.
