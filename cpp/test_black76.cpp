#include "black76.hpp"

#include <cstdio>
#include <functional>

using namespace black76;

namespace {

int failures = 0;

void expect(bool ok, const char* what, const Contract& c, double vol) {
    if (ok) return;
    ++failures;
    std::printf("FAILED %s: %s F=%g K=%g D=%g T=%g vol=%g\n", what, c.type == Type::call ? "call" : "put", c.forward,
                c.strike, c.discount, c.years, vol);
}

bool near(double a, double b, double tolerance) { return std::abs(a - b) <= tolerance; }

template <class Error>
bool throws(const std::function<void()>& f) {
    try {
        f();
    } catch (const Error&) {
        return true;
    }
    return false;
}

void grid() {
    for (const double f : {0.5, 100.0, 95000.0})
        for (const double ratio : {0.3, 0.7, 0.95, 1.0, 1.05, 1.5, 3.0})
            for (const double years : {1.0 / 365, 0.1, 1.0, 5.0})
                for (const double vol : {0.05, 0.2, 0.6, 1.5}) {
                    const double k = f * ratio, d = std::exp(-0.03 * years);
                    const Contract call{Type::call, f, k, d, years}, put{Type::put, f, k, d, years};
                    const Value a = value(call, vol), b = value(put, vol);
                    expect(near(a.price - b.price, d * (f - k), 1e-13 * f), "put-call parity", call, vol);
                    expect(near(a.delta - b.delta, d, 1e-14), "delta parity", call, vol);
                    expect(a.vega == b.vega && a.vega >= 0, "call and put share vega", call, vol);
                    for (const Contract& c : {call, put}) {
                        const Value v = value(c, vol);
                        const double limit = d * (c.type == Type::call ? f : k);
                        expect(v.price >= d * intrinsic(c) && v.price <= limit, "no-arbitrage limits", c, vol);
                        // Central differences know nothing about the formulas for the sensitivities.
                        const double h = 1e-5 * f, e = 1e-5;
                        Contract up = c, down = c;
                        up.forward += h, down.forward -= h;
                        expect(near(v.delta, (value(up, vol).price - value(down, vol).price) / (2 * h), 2e-6), "delta", c, vol);
                        expect(near(v.vega / f, (value(c, vol + e).price - value(c, vol - e).price) / (2 * e) / f, 1e-7),
                               "vega", c, vol);
                        // Recovering volatility is only possible while the price depends on it.
                        if (v.price - d * intrinsic(c) > 1e-9 * f) {
                            const double found = implied_volatility(c, v.price);
                            expect(near(value(c, found).price, v.price, 1e-13 * f), "implied volatility reprices", c, vol);
                            expect(near(found, vol, 1e-14 * f / v.vega + 1e-12), "implied volatility", c, vol);
                        }
                    }
                }
}

void edges() {
    const Contract in{Type::call, 110, 100, 0.9, 0}, out{Type::put, 110, 100, 0.9, 0}, at{Type::call, 100, 100, 0.9, 0};
    expect(near(value(in, 0.5).price, 9, 1e-14) && value(in, 0.5).delta == 0.9 && value(in, 0.5).vega == 0, "expiry, in", in, 0.5);
    expect(value(out, 0.5).price == 0 && value(out, 0.5).delta == 0, "expiry, out", out, 0.5);
    expect(value(at, 0.5).price == 0 && value(at, 0.5).delta == 0.45, "expiry, at the strike", at, 0.5);
    const Contract c{Type::call, 110, 100, 0.9, 1};
    expect(near(value(c, 0).price, 9, 1e-14) && value(c, 0).delta == 0.9, "zero volatility", c, 0);
    expect(implied_volatility({Type::call, 90, 100, 0.9, 1}, 0) == 0, "worthless option implies zero", c, 0);

    // A price of about 1e-20 still gives its volatility back.
    const Contract tail{Type::call, 100, 200, 1, 0.1};
    const double tiny = value(tail, 0.25).price;
    expect(tiny > 0 && tiny < 1e-15 && near(implied_volatility(tail, tiny), 0.25, 1e-10), "far tail", tail, 0.25);

    // A price exactly at discounted intrinsic value implies zero, whatever way it was rounded.
    const Contract floor{Type::call, 100, 90, 0.98, 1};
    expect(implied_volatility(floor, 9.8) == 0, "at intrinsic", floor, 0);
    for (int i = 1; i < 400; ++i) {
        const Contract x{Type::put, 100, 100 + 0.37 * i, 0.9 + 0.00025 * i, 1};
        const double price = x.discount * intrinsic(x);
        for (const double p : {price, std::nextafter(price, 0.0), std::nextafter(price, 1e9)})
            expect(implied_volatility(x, p) == 0, "at intrinsic, rounded", x, 0);
    }
    // At the strike, price is forward * vol / sqrt(2 pi) for tiny volatility.
    for (const double vol : {1e-4, 1e-8, 1e-12}) {
        const Contract x{Type::call, 100, 100, 1, 1};
        const double price = value(x, vol).price, exact = 100 * vol / std::sqrt(2 * std::numbers::pi);
        expect(near(price / exact, 1, 1e-9) && near(implied_volatility(x, price) / vol, 1, 1e-12), "tiny, at the strike", x, vol);
    }

    using Bad = std::invalid_argument;
    using None = std::domain_error;
    const double nan = std::numeric_limits<double>::quiet_NaN();
    expect(throws<None>([&] { implied_volatility(c, 8.9); }), "below intrinsic", c, 0);
    expect(throws<None>([&] { implied_volatility(c, 99); }), "at the upper limit", c, 0);
    expect(throws<None>([&] { implied_volatility(in, 9); }), "implied at expiry", in, 0);
    expect(throws<Bad>([&] { implied_volatility(c, nan); }), "price not a number", c, 0);
    expect(throws<Bad>([&] { value(c, -0.1); }), "negative volatility", c, -0.1);
    expect(throws<Bad>([&] { value(c, nan); }), "volatility not a number", c, 0);
    expect(throws<Bad>([&] { value({Type::call, 0, 100, 1, 1}, 0.2); }), "zero forward", c, 0.2);
    expect(throws<Bad>([&] { value({Type::call, 100, 100, 1, -1}, 0.2); }), "negative time", c, 0.2);
}

}  // namespace

int main() {
    grid();
    edges();
    std::printf(failures ? "%d checks failed\n" : "all checks passed\n", failures);
    return failures != 0;
}
