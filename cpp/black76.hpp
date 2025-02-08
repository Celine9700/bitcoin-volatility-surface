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
