// A volatility surface from option quotes: filter, imply, fit one SVI curve per expiry, check for arbitrage.
// k is log(strike / forward) and w is total variance, volatility squared times years.
#pragma once
#include "black76.hpp"

#include <array>
#include <map>
#include <ranges>
#include <string>
#include <vector>

namespace surface {

using black76::Contract;
using black76::Type;

struct Quote {
    std::string expiry;
    double years, forward;
    Type type;
    double strike, bid, ask;  // prices as a fraction of the forward, which is how bitcoin-settled options trade
};

// Gatheral's raw SVI: w(k) = a + b (rho (k - m) + sqrt((k - m)^2 + sigma^2))
struct Svi {
    double a, b, rho, m, sigma;

    double variance(double k) const { return a + b * (rho * (k - m) + std::hypot(k - m, sigma)); }
    double slope(double k) const { return b * (rho + (k - m) / std::hypot(k - m, sigma)); }
    double curvature(double k) const { return b * sigma * sigma / std::pow(std::hypot(k - m, sigma), 3); }
    // Proportional to the probability density at k. Below zero, some butterfly spread has a negative price.
    double density_factor(double k) const {
        const double w = variance(k), d = slope(k), x = 1 - k * d / (2 * w);
        return x * x - d * d / 4 * (1 / w + 0.25) + curvature(k) / 2;
    }
    double volatility(double k, double years) const { return std::sqrt(variance(k) / years); }
};

struct Rules {
    double min_years = 2.0 / 365;     // the last two days move with every tick of the forward
    double min_price = 0.0005;        // Below five ticks, a single tick (0.0001) exceeds 20% of the bid.
    double max_relative_spread = 0.25;
    double max_abs_k = 1.2;
};

struct Point {
    double k, vol, bid_vol, ask_vol;
    Quote quote;
};

enum class Reason { kept, one_sided, crossed, in_the_money, too_short, too_cheap, too_wide, too_far, no_volatility };
inline constexpr std::array kReasons{"kept", "one_sided", "crossed", "in_the_money", "too_short", "too_cheap", "too_wide", "too_far", "no_volatility"};

inline Reason judge(const Quote& q, const Rules& r, Point& out) {
    for (const double x : {q.years, q.forward, q.strike})
        if (!std::isfinite(x)) throw std::invalid_argument("quote fields must be numbers");
    if (q.forward <= 0 || q.strike <= 0) throw std::invalid_argument("forward and strike must be positive");
    if (!(q.bid > 0) || !(q.ask > 0) || !std::isfinite(q.bid) || !std::isfinite(q.ask)) return Reason::one_sided;
    if (q.ask < q.bid) return Reason::crossed;
    const double k = std::log(q.strike / q.forward), mid = (q.bid + q.ask) / 2;
    // Each strike is used once, through the option without intrinsic value. Its price is all time value.
    if (q.type == Type::call ? k < 0 : k >= 0) return Reason::in_the_money;
    if (q.years < r.min_years) return Reason::too_short;
    if (q.bid < r.min_price) return Reason::too_cheap;
    if ((q.ask - q.bid) / mid > r.max_relative_spread) return Reason::too_wide;
    if (std::abs(k) > r.max_abs_k) return Reason::too_far;
    const Contract c{q.type, q.forward, q.strike, 1, q.years};
    try {
        const auto vol = [&](double price) { return black76::implied_volatility(c, price * q.forward); };
        out = {k, vol(mid), vol(q.bid), vol(q.ask), q};
    } catch (const std::domain_error&) {
        return Reason::no_volatility;
    }
    return Reason::kept;
}

inline constexpr double kGridEdge = 1.5, kGridStep = 0.02;

struct Arbitrage {
    double least_density = std::numeric_limits<double>::infinity();   // smallest density factor
    double least_calendar = std::numeric_limits<double>::infinity();  // smallest rise in variance to the next expiry
    double wing_slope = 0;                                            // must not exceed 2
    bool free() const { return least_density >= 0 && least_calendar >= 0 && wing_slope <= 2; }
};

inline Arbitrage check(const Svi& s, const Svi* after, double step = kGridStep / 4) {
    Arbitrage out;
    const int n = static_cast<int>(std::lround(2 * kGridEdge / step));
    for (int i = 0; i <= n; ++i) {
        const double k = -kGridEdge + i * step;
        out.least_density = std::min(out.least_density, s.variance(k) > 0 ? s.density_factor(k) : -1.0);
        if (after) out.least_calendar = std::min(out.least_calendar, after->variance(k) - s.variance(k));
    }
    out.wing_slope = s.b * (1 + std::abs(s.rho));
    return out;
}

using Vec = std::array<double, 5>;

// Nelder and Mead's simplex search. Derivative-free, so the penalties below may have corners.
template <class F>
Vec minimise(F&& f, Vec x, double size, int steps) {
    std::array<std::pair<double, Vec>, 6> s;
    s[0] = {f(x), x};
    for (std::size_t i = 0; i < 5; ++i) {
        Vec y = x;
        y[i] += size;
        s[i + 1] = {f(y), y};
    }
    const auto order = [&] { std::ranges::sort(s, {}, &std::pair<double, Vec>::first); };
    order();
    for (int n = 0; n < steps && s[5].first - s[0].first > 1e-13 * (1 + s[0].first); ++n) {
        Vec centre{};
        for (std::size_t i = 0; i < 5; ++i)
            for (std::size_t j = 0; j < 5; ++j) centre[j] += s[i].second[j] / 5;
        const auto along = [&](double t) {
            Vec y;
            for (std::size_t j = 0; j < 5; ++j) y[j] = centre[j] + t * (s[5].second[j] - centre[j]);
            return std::pair{f(y), y};
        };
        const auto reflected = along(-1);
        if (reflected.first < s[0].first) {
            s[5] = std::min(reflected, along(-2));
        } else if (reflected.first < s[4].first) {
            s[5] = reflected;
        } else {
            const auto inner = reflected.first < s[5].first ? along(-0.5) : along(0.5);
            if (inner.first < std::min(reflected.first, s[5].first)) {
                s[5] = inner;
            } else {
                for (std::size_t i = 1; i < 6; ++i) {
                    for (std::size_t j = 0; j < 5; ++j) s[i].second[j] = (s[i].second[j] + s[0].second[j]) / 2;
                    s[i].first = f(s[i].second);
                }
            }
        }
        order();
    }
    return s[0].second;
}

// Weighted least squares in volatility. A quote counts less when its own bid and ask disagree more.
inline Svi fit(const std::vector<Point>& points, double years, const Svi* after) {
    if (points.size() < 6) throw std::invalid_argument("at least six quotes are needed for five parameters");
    // Free variables: log of the lowest variance, log b, atanh rho, m, log sigma. All real numbers are allowed.
    const auto decode = [](const Vec& x) {
        const double b = std::exp(x[1]), rho = std::tanh(x[2]), sigma = std::exp(x[4]);
        return Svi{std::exp(x[0]) - b * sigma * std::sqrt(1 - rho * rho), b, rho, x[3], sigma};
    };
    double lowest = points[0].vol, total = 0;
    for (const auto& p : points) lowest = std::min(lowest, p.vol);
    std::vector<double> weight;
    for (const auto& p : points) {
        // Cap the weight so one unusually tight quote can't dominate the fit.
        const double half = std::max((p.ask_vol - p.bid_vol) / 2, 0.0025);
        weight.push_back(1 / (half * half));
        total += weight.back();
    }
    const auto loss = [&](const Vec& x) {
        const Svi s = decode(x);
        double error = 0, broken = 0;
        for (std::size_t i = 0; i < points.size(); ++i) {
            const double d = s.volatility(points[i].k, years) - points[i].vol;
            error += weight[i] * d * d / total;
        }
        const Arbitrage a = check(s, after, kGridStep);
        const auto below = [&](double value, double margin) { broken += std::max(0.0, margin - value); };
        below(a.least_density, 1e-3);
        if (after) below(a.least_calendar / years, 1e-4);
        below(2 - a.wing_slope, 1e-3);
        const double out = error + broken;
        return std::isfinite(out) ? out : 1e9;
    };
    Vec best{};
    double least = std::numeric_limits<double>::infinity();
    for (const double skew : {-0.4, 0.0, 0.4})
        for (const double width : {0.05, 0.3}) {
            Vec x{std::log(lowest * lowest * years), std::log(0.3 * lowest * std::sqrt(years)), skew, 0, std::log(width)};
            for (const double size : {0.3, 0.1, 0.03}) x = minimise(loss, x, size, 600);  // restarts escape a flat simplex
            if (const double l = loss(x); l < least) least = l, best = x;
        }
    return decode(best);
}

struct Errors {
    std::size_t quotes{};
    double rmse_vol{}, worst_vol{}, rmse_price{};  // price as a fraction of the forward
    double inside{};                               // share of quotes whose model price lies between bid and ask
};

inline Errors errors(const Svi& s, const std::vector<Point>& points, double years) {
    Errors e;
    e.quotes = points.size();
    if (points.empty()) return e;
    for (const auto& p : points) {
        const double vol = s.volatility(p.k, years), d = vol - p.vol;
        const auto& q = p.quote;
        const double price = black76::value({q.type, q.forward, q.strike, 1, years}, vol).price / q.forward;
        e.rmse_vol += d * d;
        e.worst_vol = std::max(e.worst_vol, std::abs(d));
        e.rmse_price += std::pow(price - (q.bid + q.ask) / 2, 2);
        e.inside += price >= q.bid && price <= q.ask;
    }
    const auto n = static_cast<double>(points.size());
    e.rmse_vol = std::sqrt(e.rmse_vol / n), e.rmse_price = std::sqrt(e.rmse_price / n), e.inside /= n;
    return e;
}

struct Slice {
    std::string expiry;
    double years, forward;
    Svi svi;
    Arbitrage arbitrage;
    Errors fitted, held_out;  // held out: fit on every other strike, measured on the rest
};

struct Surface {
    std::vector<Slice> slices;  // by time to expiry
    std::array<std::size_t, kReasons.size()> counts{};
    std::vector<std::string> skipped;  // expiries with too few usable quotes

    // Between expiries, total variance is linear in time at a fixed k. That keeps it rising.
    double volatility(double k, double years) const {
        if (slices.empty() || !(years > 0)) throw std::invalid_argument("no surface at this time");
        const auto next = std::ranges::lower_bound(slices, years, {}, &Slice::years);
        if (next == slices.end()) throw std::invalid_argument("beyond the last expiry");
        if (next == slices.begin()) return next->svi.volatility(k, next->years);
        const auto prev = std::prev(next);
        const double t = (years - prev->years) / (next->years - prev->years);
        return std::sqrt(((1 - t) * prev->svi.variance(k) + t * next->svi.variance(k)) / years);
    }
};

inline Surface build(const std::vector<Quote>& quotes, const Rules& rules = {}) {
    Surface out;
    std::map<std::pair<double, std::string>, std::vector<Point>> by_expiry;
    for (const auto& q : quotes) {
        Point p;
        const Reason r = judge(q, rules, p);
        ++out.counts[static_cast<std::size_t>(r)];
        if (r == Reason::kept) by_expiry[{q.years, q.expiry}].push_back(p);
    }
    // Go from the last expiry to the first. Long expiries are quoted at far strikes and short ones are not,
    // so when two curves would cross in the wings, the one that is only extrapolating there gives way.
    std::vector<Svi> half;  // the held-out fits form their own surface, so nothing leaks between the two
    for (auto& [key, points] : by_expiry | std::views::reverse) {
        std::ranges::sort(points, {}, &Point::k);
        std::vector<Point> train, test;
        for (std::size_t i = 0; i < points.size(); ++i) (i % 2 ? test : train).push_back(points[i]);
        if (train.size() < 6) {
            out.skipped.push_back(key.second);
            continue;
        }
        const double years = key.first;
        const Svi* after = out.slices.empty() ? nullptr : &out.slices.back().svi;
        const Svi s = fit(points, years, after);
        half.push_back(fit(train, years, half.empty() ? nullptr : &half.back()));
        out.slices.push_back({key.second, years, points[0].quote.forward, s, check(s, after), errors(s, points, years),
                              errors(half.back(), test, years)});
    }
    std::ranges::reverse(out.slices);
    return out;
}

// Riskless trades available in the raw quotes of one expiry, before any model: buy at the ask, sell at the bid.
struct Executable {
    std::size_t vertical_tests{}, vertical{}, butterfly_tests{}, butterfly{};
};

inline Executable executable_arbitrage(const std::vector<Quote>& quotes) {
    std::map<std::pair<std::string, Type>, std::map<double, const Quote*>> chains;
    for (const auto& q : quotes)
        if (q.bid > 0 && q.ask > 0) chains[{q.expiry, q.type}][q.strike] = &q;
    Executable e;
    constexpr double kTiny = 1e-12;
    for (const auto& [key, chain] : chains) {
        std::vector<const Quote*> x;
        for (const auto& [strike, q] : chain) x.push_back(q);
        const bool call = key.second == Type::call;
        for (std::size_t i = 0; i + 1 < x.size(); ++i) {
            const Quote &low = *x[i], &high = *x[i + 1];
            ++e.vertical_tests;  // a call with a lower strike, or a put with a higher one, is worth at least as much
            e.vertical += call ? low.ask < high.bid - kTiny : high.ask < low.bid - kTiny;
            if (i + 2 >= x.size()) continue;
            const Quote& far = *x[i + 2];
            const double t = (far.strike - high.strike) / (far.strike - low.strike);
            ++e.butterfly_tests;
            e.butterfly += t * low.ask + (1 - t) * far.ask < high.bid - kTiny;
        }
    }
    return e;
}

}  // namespace surface
