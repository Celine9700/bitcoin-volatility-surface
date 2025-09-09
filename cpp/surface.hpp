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
