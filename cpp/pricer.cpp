// pricer value    < "call|put forward strike discount years volatility" lines  > "price delta vega" lines
// pricer implied  < "call|put forward strike discount years price" lines       > volatility lines
// pricer bench
// A line that cannot be priced gives "error <reason>" and the rest still run.
#include "black76.hpp"

#include <chrono>
#include <cstdio>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

using namespace black76;

namespace {

void run(bool implied) {
    std::string line;
    while (std::getline(std::cin, line)) {
        try {
            std::istringstream in(line);
            std::string type, extra;
            Contract c{};
            double last{};
            if (!(in >> type >> c.forward >> c.strike >> c.discount >> c.years >> last) || in >> extra ||
                (type != "call" && type != "put"))
                throw std::invalid_argument("expected: call|put and five numbers");
            c.type = type == "call" ? Type::call : Type::put;
            if (implied) {
                std::printf("%.17g\n", implied_volatility(c, last));
            } else {
                const Value v = value(c, last);
                std::printf("%.17g %.17g %.17g\n", v.price, v.delta, v.vega);
            }
        } catch (const std::logic_error& e) {
            std::printf("error %s\n", e.what());
        }
    }
}

void bench() {
    std::vector<std::pair<Contract, double>> cases;
    for (const double strike : {60000., 75000., 90000., 100000., 110000., 130000., 160000.})
        for (const double years : {0.02, 0.1, 0.25, 0.5, 1.0})
            for (const double vol : {0.3, 0.6, 0.9})
                for (const Type type : {Type::call, Type::put})
                    cases.push_back({{type, 100000, strike, 0.98, years}, vol});
    using Clock = std::chrono::steady_clock;
    constexpr int kPasses = 200;
    const auto timed = [&](const char* name, auto&& f) {
        std::vector<double> runs;
        double sink = 0;
        for (int repeat = 0; repeat < 6; ++repeat) {
            const auto begin = Clock::now();
            for (int i = 0; i < kPasses; ++i)
                for (std::size_t j = 0; j < cases.size(); ++j) sink += f(j);
            const double ns = std::chrono::duration<double, std::nano>(Clock::now() - begin).count();
            if (repeat > 0) runs.push_back(ns / kPasses / static_cast<double>(cases.size()));  // first run warms up
        }
        std::ranges::sort(runs);
        std::printf("%-20s median %7.1f ns each (runs %.1f to %.1f)%s\n", name, runs[2], runs.front(), runs.back(),
                    std::isfinite(sink) ? "" : " invalid");
    };
    std::vector<double> prices;
    for (const auto& [c, vol] : cases) prices.push_back(value(c, vol).price);
    timed("price, delta, vega", [&](std::size_t j) { return value(cases[j].first, cases[j].second).price; });
    timed("implied volatility", [&](std::size_t j) {
        try {
            return implied_volatility(cases[j].first, prices[j]);
        } catch (const std::domain_error&) {
            return 0.0;  // rounding can put a deep in-the-money price a hair below intrinsic
        }
    });
}

}  // namespace

int main(int argc, char** argv) {
    const std::string mode = argc == 2 ? argv[1] : "";
    if (mode == "value" || mode == "implied") run(mode == "implied");
    else if (mode == "bench") bench();
    else {
        std::cerr << "usage: pricer value|implied|bench\n";
        return 2;
    }
    return std::fflush(stdout) == 0 ? 0 : 1;
}
