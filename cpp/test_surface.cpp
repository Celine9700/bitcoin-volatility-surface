#include "surface.hpp"

#include <cstdio>

using namespace surface;

namespace {

int failures = 0;

void expect(bool ok, const char* what) {
    if (ok) return;
    ++failures;
    std::printf("FAILED %s\n", what);
}

const Svi kNear{0.004, 0.05, -0.3, 0.01, 0.12}, kFar{0.03, 0.12, -0.25, 0.02, 0.25};

// Quotes priced from a known curve, `spread` wide in relative terms, with alternating noise in volatility.
std::vector<Quote> invent(const char* expiry, double years, const Svi& s, double spread, double noise = 0) {
    std::vector<Quote> out;
    const double f = 90000;
    int i = 0;
    for (double k = -0.6; k < 0.601; k += 0.05) {
        const double strike = f * std::exp(k), vol = s.volatility(k, years) + (++i % 2 ? noise : -noise);
        for (const Type t : {Type::call, Type::put}) {
            const double price = black76::value({t, f, strike, 1, years}, vol).price / f;
            out.push_back({expiry, years, f, t, strike, price * (1 - spread / 2), price * (1 + spread / 2)});
        }
    }
    return out;
}

std::vector<Quote> both(double noise = 0) {
    auto q = invent("near", 0.1, kNear, 0.02, noise);
    for (const auto& x : invent("far", 0.5, kFar, 0.02, noise)) q.push_back(x);
    return q;
}

void formulas() {
    for (double k = -1; k <= 1; k += 0.13) {
        const double h = 1e-5;
        expect(std::abs(kFar.slope(k) - (kFar.variance(k + h) - kFar.variance(k - h)) / (2 * h)) < 1e-9, "slope");
        expect(std::abs(kFar.curvature(k) - (kFar.slope(k + h) - kFar.slope(k - h)) / (2 * h)) < 1e-8, "curvature");
        // The factor must match the second derivative of call prices, which uses only the pricer.
        const double e = 1e-3, years = 0.5;
        const auto call = [&](double strike) {
            return black76::value({Type::call, 1, strike, 1, years}, kFar.volatility(std::log(strike), years)).price;
        };
        const double strike = std::exp(k), w = kFar.variance(k);
        const double direct = (call(strike + e) - 2 * call(strike) + call(strike - e)) / (e * e);
        const double d2 = -k / std::sqrt(w) - std::sqrt(w) / 2;
        expect(std::abs(direct - kFar.density_factor(k) * black76::density(d2) / (strike * std::sqrt(w))) < 2e-4, "density");
    }
}

void arbitrage_is_found() {
    // A known curve with positive variance everywhere and a negative density (Gatheral and Jacquier, 2014, example 3.1).
    const Svi vogt{-0.0410, 0.1331, 0.3060, 0.3586, 0.4153};
    expect(check(vogt, nullptr).least_density < 0 && !check(vogt, nullptr).free(), "butterfly arbitrage");
    expect(check(kFar, nullptr).free() && check(kNear, &kFar).free(), "clean curves pass");
    expect(!check(kFar, &kNear).free(), "calendar arbitrage");
    expect(!check({0.01, 1.5, 0.5, 0, 0.1}, nullptr).free(), "wing too steep");

    auto q = both();
    expect(executable_arbitrage(q).vertical == 0 && executable_arbitrage(q).butterfly == 0, "clean quotes pass");
    q[20].bid = q[18].ask * 1.5, q[20].ask = q[20].bid * 1.02;  // a call now sells above the cheaper strike's ask
    const Executable e = executable_arbitrage(q);
    expect(e.vertical >= 1 && e.butterfly >= 1, "riskless trades in raw quotes");
}

void known_surface_is_recovered() {
    const Surface s = build(both());
    expect(s.slices.size() == 2 && s.skipped.empty(), "two expiries");
    for (const auto& x : s.slices) {
        expect(x.fitted.worst_vol < 2e-4 && x.held_out.worst_vol < 5e-4, "exact quotes are matched");
        expect(x.fitted.inside == 1 && x.held_out.inside == 1, "prices inside the spread");
        expect(x.arbitrage.free(), "recovered surface is free of arbitrage");
    }
    const double middle = s.volatility(0.1, 0.3), a = kNear.variance(0.1), b = kFar.variance(0.1);
    expect(std::abs(middle * middle * 0.3 - (a + b) / 2) < 1e-4, "halfway in time is halfway in variance");
    bool threw = false;
    try { (void)s.volatility(0, 2); } catch (const std::invalid_argument&) { threw = true; }
    expect(threw, "no guess beyond the last expiry");
}

void bad_quotes_do_not_create_arbitrage() {
    // The later expiry is quoted with less total variance than the earlier one. No honest fit can match both.
    auto q = invent("near", 0.1, kNear, 0.02, 0.01);
    Svi low = kNear;
    low.a -= 0.003;
    for (const auto& x : invent("far", 0.12, low, 0.02, 0.01)) q.push_back(x);
    const Surface s = build(q);
    expect(s.slices.size() == 2, "both fitted");
    for (const auto& x : s.slices) expect(x.arbitrage.free(), "noisy quotes still give a clean surface");
    expect(s.slices[0].fitted.rmse_vol + s.slices[1].fitted.rmse_vol > 0.01, "the conflict shows up as pricing error");
}

// A short expiry quoted only near the forward must not push up a later one that is quoted at far strikes.
void short_wings_give_way() {
    std::vector<Quote> q;
    const Svi steep{0.001, 0.15, 0, 0, 0.05};
    for (const auto& x : invent("near", 0.05, steep, 0.02))
        if (std::abs(std::log(x.strike / x.forward)) < 0.36) q.push_back(x);
    for (const auto& x : invent("far", 0.5, kFar, 0.02)) q.push_back(x);
    expect(steep.variance(1.5) > kFar.variance(1.5), "the extrapolated curves cross");
    const Surface s = build(q);
    expect(s.slices.size() == 2, "both expiries fitted");
    if (s.slices.size() != 2) return;
    expect(s.slices[0].arbitrage.free() && s.slices[1].arbitrage.free(), "no crossing after the fit");
    expect(s.slices[1].fitted.worst_vol < 2e-4, "the well quoted expiry is untouched");
}

void filters() {
    const double years = 0.25, f = 100000;
    const Quote good{"x", years, f, Type::call, 110000, 0.050, 0.052};
    const auto reason = [&](auto change) {
        Quote q = good;
        change(q);
        Point p;
        return judge(q, {}, p);
    };
    expect(reason([](Quote&) {}) == Reason::kept, "good quote");
    expect(reason([](Quote& q) { q.bid = 0; }) == Reason::one_sided, "no bid");
    expect(reason([](Quote& q) { q.ask = std::numeric_limits<double>::quiet_NaN(); }) == Reason::one_sided, "missing ask");
    expect(reason([](Quote& q) { q.ask = 0.049; }) == Reason::crossed, "crossed");
    expect(reason([](Quote& q) { q.type = Type::put; }) == Reason::in_the_money, "in the money");
    expect(reason([](Quote& q) { q.years = 1.0 / 365; }) == Reason::too_short, "too short");
    expect(reason([](Quote& q) { q.bid = 0.0004, q.ask = 0.0005; }) == Reason::too_cheap, "too cheap");
    expect(reason([](Quote& q) { q.ask = 0.08; }) == Reason::too_wide, "too wide");
    expect(reason([](Quote& q) { q.strike = 400000; }) == Reason::too_far, "too far");
    expect(reason([](Quote& q) { q.bid = 1.1, q.ask = 1.2; }) == Reason::no_volatility, "above the forward");
    bool threw = false;
    try { (void)reason([](Quote& q) { q.strike = -1; }); } catch (const std::invalid_argument&) { threw = true; }
    expect(threw, "negative strike is an error");
    const Surface s = build({good, good});
    expect(s.slices.empty() && s.skipped.size() == 1 && s.counts[0] == 2, "too few quotes to fit");
}

}  // namespace

int main() {
    formulas();
    arbitrage_is_found();
    known_surface_is_recovered();
    bad_quotes_do_not_create_arbitrage();
    short_wings_give_way();
    filters();
    std::printf(failures ? "%d checks failed\n" : "all checks passed\n", failures);
    return failures != 0;
}
