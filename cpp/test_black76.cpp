#include "black76.hpp"

#include <cstdio>
#include <functional>

using namespace black76;

namespace {

int failures = 0;

void expect(bool ok, const char* what, const Contract& c, double vol) {
    if (ok) return;
