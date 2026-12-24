// European options on a forward or futures price (Black, 1976).
#pragma once
#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <stdexcept>

namespace black76 {

enum class Type { call, put };

struct Contract {
    Type type;
    double forward, strike;
    double discount;  // value today of 1 paid at expiry
    double years;
};

struct Value {
    double price;
    double delta;  // change in price per 1.00 move in the forward
    double vega;   // change in price per 1.00 move in volatility, so 0.01 of it is one vol point
};

inline double density(double x) { return std::exp(-0.5 * x * x) * std::numbers::inv_sqrtpi / std::numbers::sqrt2; }
inline double cumulative(double x) { return 0.5 * std::erfc(-x / std::numbers::sqrt2); }  // keeps its digits far in the tail

inline void check(const Contract& c) {
    const auto positive = [](double x) { return std::isfinite(x) && x > 0; };
    if (!positive(c.forward) || !positive(c.strike) || !positive(c.discount))
        throw std::invalid_argument("forward, strike and discount must be positive");
    if (!std::isfinite(c.years) || c.years < 0) throw std::invalid_argument("time to expiry cannot be negative");
}

inline double intrinsic(const Contract& c) {  // undiscounted
    return std::max(c.type == Type::call ? c.forward - c.strike : c.strike - c.forward, 0.0);
}

namespace detail {

// Undiscounted value of whichever of the call and put is out of the money.
// It has no intrinsic part to swamp a small time value.
inline double time_value(double forward, double strike, double deviation) {
    if (deviation <= 0) return 0;
    // At the strike the two terms below nearly cancel, and this is the same quantity without the loss.
    if (forward == strike) return forward * std::erf(deviation / (2 * std::numbers::sqrt2));
    const double d1 = std::log(forward / strike) / deviation + 0.5 * deviation, d2 = d1 - deviation;
    const double value = strike >= forward ? forward * cumulative(d1) - strike * cumulative(d2)
                                           : strike * cumulative(-d2) - forward * cumulative(-d1);
    return std::max(value, 0.0);
}

}  // namespace detail

inline Value value(const Contract& c, double volatility) {
    check(c);
    if (!std::isfinite(volatility) || volatility < 0) throw std::invalid_argument("volatility cannot be negative");
    const double sign = c.type == Type::call ? 1 : -1;
    const double root = std::sqrt(c.years), deviation = volatility * root;
    // With no uncertainty left, d1 is plus or minus infinity, or zero exactly at the strike.
    const double moneyness = std::log(c.forward / c.strike);
    const double d1 = deviation > 0      ? moneyness / deviation + 0.5 * deviation
                      : moneyness == 0.0 ? 0.0
                                         : std::copysign(std::numeric_limits<double>::infinity(), moneyness);
    return {c.discount * (intrinsic(c) + detail::time_value(c.forward, c.strike, deviation)),
            c.discount * sign * cumulative(sign * d1), c.discount * c.forward * density(d1) * root};
}

// The volatility that reproduces `price`. Throws if no volatility can.
inline double implied_volatility(const Contract& c, double price) {
    check(c);
    if (!std::isfinite(price)) throw std::invalid_argument("price must be a number");
    if (c.years == 0) throw std::domain_error("no volatility is implied at expiry");
    // A call and a put at the same strike share one time value, so solve for the out-of-the-money one.
    // Compare with the limits as they are quoted, discounted. Dividing the price by the discount first
    // would turn its last-digit rounding into a volatility.
    const double floor = c.discount * intrinsic(c), excess = price - floor;
    const double rounding = 4 * std::numeric_limits<double>::epsilon() * floor;  // zero out of the money
    if (excess < -rounding) throw std::domain_error("price is below intrinsic value");
    if (price >= c.discount * (c.type == Type::call ? c.forward : c.strike))
        throw std::domain_error("price is above its no-arbitrage limit");
    if (excess <= rounding) return 0;
    const double target = excess / c.discount;

    // Solve for deviation = volatility * sqrt(years). The value rises with it, from 0 to the ceiling.
    double low = 0, high = 1;
    while (detail::time_value(c.forward, c.strike, high) < target) {
        low = high;
        high *= 2;
        if (high > 128) throw std::domain_error("price is too close to its no-arbitrage limit");
    }
    // Newton steps on log(value), which stays well scaled for tiny prices. Any step that leaves
    // the bracket is replaced by bisection, so it always converges.
    const double moneyness = std::log(c.forward / c.strike);
    double x = std::clamp(std::sqrt(2 * std::abs(moneyness)), low + 0.01 * (high - low), high);
    for (int i = 0; i < 200; ++i) {
        const double value = detail::time_value(c.forward, c.strike, x);
        if (value == target) break;
        (value < target ? low : high) = x;
        const double slope = c.forward * density(moneyness / x + 0.5 * x);
        double next = value > 0 && slope > 0 ? x - std::log(value / target) * value / slope : low;
        if (!(next > low && next < high)) next = 0.5 * (low + high);
        const bool done = std::abs(next - x) <= 2 * std::numeric_limits<double>::epsilon() * x;
        x = next;
        if (done) break;
    }
    return x / std::sqrt(c.years);
}

}  // namespace black76
