// surface < quotes   One quote per line: expiry years forward call|put strike bid ask
// Prices are fractions of the forward. Writes one JSON object.
#include "surface.hpp"

#include <chrono>
#include <cstdio>
#include <iostream>
#include <sstream>

using namespace surface;

int main() try {
    std::vector<Quote> quotes;
    std::string line, type, extra;
    while (std::getline(std::cin, line)) {
        Quote q;
        std::istringstream in(line);
        if (!(in >> q.expiry >> q.years >> q.forward >> type >> q.strike >> q.bid >> q.ask) || in >> extra ||
            (type != "call" && type != "put") || q.expiry.find_first_of("\"\\") != std::string::npos)
            throw std::invalid_argument("line " + std::to_string(quotes.size() + 1) + " should be: expiry years forward call|put strike bid ask");
        q.type = type == "call" ? Type::call : Type::put;
        quotes.push_back(q);
    }
    const auto begin = std::chrono::steady_clock::now();
    const Surface s = build(quotes);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count();
    const Executable e = executable_arbitrage(quotes);
    std::printf("{\"quotes\": %zu, \"filters\": {", quotes.size());
    for (std::size_t i = 0; i < kReasons.size(); ++i) std::printf("%s\"%s\": %zu", i ? ", " : "", kReasons[i], s.counts[i]);
    std::printf("}, \"raw_quotes\": {\"vertical_tests\": %zu, \"vertical_violations\": %zu, \"butterfly_tests\": %zu, \"butterfly_violations\": %zu}",
                e.vertical_tests, e.vertical, e.butterfly_tests, e.butterfly);
    std::printf(", \"skipped\": [");
    for (std::size_t i = 0; i < s.skipped.size(); ++i) std::printf("%s\"%s\"", i ? ", " : "", s.skipped[i].c_str());
    std::printf("], \"fit_ms\": %.1f, \"slices\": [", ms);
    const auto print = [](const char* name, const Errors& x) {
        std::printf(", \"%s\": {\"quotes\": %zu, \"rmse_vol\": %.6g, \"worst_vol\": %.6g, \"rmse_price\": %.6g, \"inside_spread\": %.4f}",
                    name, x.quotes, x.rmse_vol, x.worst_vol, x.rmse_price, x.inside);
    };
    for (std::size_t i = 0; i < s.slices.size(); ++i) {
        const Slice& x = s.slices[i];
        std::printf("%s\n{\"expiry\": \"%s\", \"years\": %.8f, \"forward\": %.2f, \"a\": %.10g, \"b\": %.10g, \"rho\": %.10g, \"m\": %.10g, "
                    "\"sigma\": %.10g, \"vol_at_forward\": %.6f, \"least_density\": %.6g, \"wing_slope\": %.6g, \"arbitrage_free\": %s",
                    i ? "," : "", x.expiry.c_str(), x.years, x.forward, x.svi.a, x.svi.b, x.svi.rho, x.svi.m, x.svi.sigma,
                    x.svi.volatility(0, x.years), x.arbitrage.least_density, x.arbitrage.wing_slope, x.arbitrage.free() ? "true" : "false");
        if (i + 1 < s.slices.size()) std::printf(", \"least_calendar\": %.6g", x.arbitrage.least_calendar);  // to the next expiry
        print("fitted", x.fitted);
        print("held_out", x.held_out);
        std::printf("}");
    }
    std::printf("]}\n");
    return std::fflush(stdout) == 0 ? 0 : 1;
} catch (const std::exception& e) {
    std::cerr << "surface: " << e.what() << '\n';
    return 1;
}
