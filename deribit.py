"""Fit the surface to one public snapshot of Deribit's bitcoin options.

  python deribit.py fetch            save every quote as it is now to cache/, with a digest
  python deribit.py fit <file>       run the C++ fit and write reports/surface.json
  python deribit.py plot             draw reports/surface.png from that report

The snapshot itself is not in the repository. The report holds its digest, the fitted curves and the errors.
"""
from datetime import UTC, datetime
import hashlib
import json
from pathlib import Path
import re
import statistics
import subprocess
import sys
from urllib.request import urlopen

HERE = Path(__file__).resolve().parent
URL = "https://www.deribit.com/api/v2/public/get_book_summary_by_currency?currency=BTC&kind=option"
REPORT = HERE / "reports" / "surface.json"
YEAR = 365 * 86400


def expiry_time(code):
    return datetime.strptime(code, "%d%b%y").replace(hour=8, tzinfo=UTC)  # Deribit options expire at 08:00 UTC


def quotes(reply):
    """Rows for the C++ program. A side with no quote becomes zero, which the filter counts as one-sided."""
    now, rows = reply["usOut"] / 1e6, []
    for x in reply["result"]:
        name = re.fullmatch(r"BTC-(\d{1,2}[A-Z]{3}\d{2})-(\d+)-([CP])", x["instrument_name"])
        if not name:
            raise ValueError(f"Unexpected instrument {x['instrument_name']}")
        code, strike, kind = name.groups()
        years = (expiry_time(code).timestamp() - now) / YEAR
        if years > 0:
            rows.append((code, years, float(x["underlying_price"]), "call" if kind == "C" else "put", float(strike),
                         x["bid_price"] or 0.0, x["ask_price"] or 0.0))
    # One forward per expiry. The exchange updates instruments one by one, so copies can differ slightly.
    forward = {c: statistics.median(r[2] for r in rows if r[0] == c) for c in {r[0] for r in rows}}
    return [(r[0], r[1], forward[r[0]], *r[3:]) for r in rows]


def surface(rows):
    program = next(p for p in (HERE / "build" / "surface.exe", HERE / "build" / "surface") if p.exists())
    done = subprocess.run([program], input="\n".join(" ".join(map(str, r)) for r in rows), capture_output=True, text=True)
    if done.returncode:
        raise RuntimeError(done.stderr.strip())
    return json.loads(done.stdout)


def parity_gap(rows):
    """Forward implied by calls and puts at the same strike, against the exchange's own, in basis points."""
    out = {}
    for code in {r[0] for r in rows}:
        sides = {k: {r[4]: (r[5] + r[6]) / 2 for r in rows if r[0] == code and r[3] == k and r[5] > 0 and r[6] > 0} for k in ("call", "put")}
        forward = next(r[2] for r in rows if r[0] == code)
        near = [s for s in sides["call"].keys() & sides["put"].keys() if abs(s / forward - 1) < 0.1]
        if near:  # with prices in bitcoin, call - put = 1 - strike / forward
            implied = [s / (1 - sides["call"][s] + sides["put"][s]) for s in near]
            out[code] = 1e4 * (statistics.median(implied) / forward - 1)
    return out


def fetch():
    raw = urlopen(URL, timeout=60).read()
    taken = datetime.fromtimestamp(json.loads(raw)["usOut"] / 1e6, UTC)
    path = HERE / "cache" / f"deribit-btc-{taken:%Y%m%dT%H%M%SZ}.json"
    path.parent.mkdir(exist_ok=True)
    path.write_bytes(raw)
    print(path)


def fit(path):
    raw = Path(path).read_bytes()
    reply = json.loads(raw)
    rows = quotes(reply)
    result = surface(rows)
    gaps = parity_gap(rows)
    for s in result["slices"]:
        s["parity_forward_gap_bp"] = gaps.get(s["expiry"])
    total = lambda part, key: sum(s[part][key] * s[part]["quotes"] for s in result["slices"]) / sum(s[part]["quotes"] for s in result["slices"])
    pooled = lambda part: {"quotes": sum(s[part]["quotes"] for s in result["slices"]), "inside_spread": total(part, "inside_spread"),
                           "rmse_vol": (sum(s[part]["rmse_vol"] ** 2 * s[part]["quotes"] for s in result["slices"])
                                        / sum(s[part]["quotes"] for s in result["slices"])) ** 0.5}
    report = {"source": URL, "taken_utc": datetime.fromtimestamp(reply["usOut"] / 1e6, UTC).isoformat(timespec="seconds"),
              "sha256": hashlib.sha256(raw).hexdigest(), "pooled": {k: pooled(k) for k in ("fitted", "held_out")}, **result}
    REPORT.parent.mkdir(exist_ok=True)
    REPORT.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(json.dumps({k: report[k] for k in ("taken_utc", "quotes", "filters", "raw_quotes", "skipped", "fit_ms", "pooled")}, indent=1))
    for s in result["slices"]:
        print(f"{s['expiry']:>8} {s['fitted']['quotes']:3} quotes  vol {s['vol_at_forward']:.3f}  rmse {s['fitted']['rmse_vol']:.4f}"
              f"  held out {s['held_out']['rmse_vol']:.4f}  free of arbitrage {s['arbitrage_free']}")


def plot():
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    import numpy as np
    r = json.loads(REPORT.read_text(encoding="utf-8"))
    fig, ax = plt.subplots(figsize=(8, 4.6))
    k = np.linspace(-0.6, 0.6, 200)
    colours = plt.cm.viridis(np.linspace(0, 0.85, len(r["slices"])))
    for s, c in zip(r["slices"], colours):
        w = s["a"] + s["b"] * (s["rho"] * (k - s["m"]) + np.hypot(k - s["m"], s["sigma"]))
        ax.plot(k, 100 * np.sqrt(w / s["years"]), color=c, label=s["expiry"])
    ax.set(xlabel="log(strike / forward)", ylabel="Implied volatility, %", title=f"Bitcoin option volatility, {r['taken_utc'][:16].replace('T', ' ')} UTC")
    ax.legend(ncol=2, fontsize=8, frameon=False)
    ax.spines[["top", "right"]].set_visible(False)
    fig.savefig(REPORT.with_suffix(".png"), dpi=140, bbox_inches="tight")


if __name__ == "__main__":
    args = sys.argv[1:]
    if args in (["fetch"], ["plot"]):
        globals()[args[0]]()
    elif len(args) == 2 and args[0] == "fit":
        fit(args[1])
    else:
        raise SystemExit(__doc__)
