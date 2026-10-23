"""The snapshot reader and the C++ surface together, on invented quotes."""
import math
from pathlib import Path
import sys

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import deribit
from test_reference import pricer

NOW = deribit.expiry_time("1JAN27").timestamp() - 40 * 86400


def snapshot():
    """Every option has 60% volatility and a 2% spread."""
    out = []
    for code in ("1JAN27", "29JAN27"):
        years = (deribit.expiry_time(code).timestamp() - NOW) / deribit.YEAR
        strikes = [90000 * math.exp(k / 20) for k in range(-10, 11)]
        strikes = [round(s) for s in strikes]
        rows = [(kind, 90000, s, 1, years, 0.6) for s in strikes for kind in ("call", "put")]
        for (kind, _, strike, *_), line in zip(rows, pricer("value", rows), strict=True):
            price = float(line.split()[0]) / 90000
            out.append({"instrument_name": f"BTC-{code}-{strike}-{kind[0].upper()}", "underlying_price": 90000.0,
                        "bid_price": price * 0.99, "ask_price": price * 1.01})
    return {"usOut": NOW * 1e6, "result": out}


def test_flat_volatility_comes_back():
    rows = deribit.quotes(snapshot())
    result = deribit.surface(rows)
    assert len(result["slices"]) == 2 and result["raw_quotes"]["vertical_violations"] == 0
    for s in result["slices"]:
        assert s["vol_at_forward"] == pytest.approx(0.6, abs=1e-3) and s["arbitrage_free"]
        assert s["held_out"]["inside_spread"] == 1
    assert all(abs(gap) < 0.1 for gap in deribit.parity_gap(rows).values())


def test_missing_sides_and_expired_options():
    reply = snapshot()
    reply["result"][0]["bid_price"] = None
    reply["result"].append({"instrument_name": "BTC-6NOV26-90000-C", "underlying_price": 1.0, "bid_price": 1.0, "ask_price": 1.0})
    rows = deribit.quotes(reply)
    assert len(rows) == len(reply["result"]) - 1 and rows[0][5] == 0
    assert deribit.surface(rows)["filters"]["one_sided"] == 1


def test_bad_input_is_an_error():
    with pytest.raises(ValueError):
        deribit.quotes({"usOut": NOW * 1e6, "result": [{"instrument_name": "ETH-1JAN27-100-C"}]})
    with pytest.raises(RuntimeError, match="line 1"):
        deribit.surface([("x", "nonsense")])
