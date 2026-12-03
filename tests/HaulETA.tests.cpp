#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "../HaulETA.cpp"
#include "doctest/doctest.h"

TEST_CASE("speed in display units") {
    CHECK(SpeedInUnits(10.0) == doctest::Approx(36.0));
}
