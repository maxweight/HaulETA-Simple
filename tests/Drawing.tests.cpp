#include "TestFixtures.h"

TEST_CASE("a shape draws only into the target it is given") {
    std::vector<uint32_t> first(6 * 5, 0);
    std::vector<uint32_t> second(6 * 5, 0);
    const PixelTarget firstTarget{first.data(), 6, 5};
    const PixelTarget secondTarget{second.data(), 6, 5};

    FillShape(firstTarget, 1.0, 1.0, 2.0, 2.0,
        [](double, double) { return -1.0; }, Solid(Rgb{255, 0, 0}));
    CHECK(first[1 * 6 + 1] == 0x00FF0000u);
    CHECK(std::count(second.begin(), second.end(), 0u) == static_cast<long>(second.size()));

    FillShape(firstTarget, 3.0, 3.0, 5.0, 5.0,
        [](double, double) { return -1.0; }, Solid(Rgb{0, 0, 255}));
    CHECK(first[3 * 6 + 3] == 0x000000FFu);
    CHECK(std::count(second.begin(), second.end(), 0u) == static_cast<long>(second.size()));

    FillShape(secondTarget, 0.0, 0.0, 2.0, 2.0,
        [](double, double) { return -1.0; }, Solid(Rgb{0, 255, 0}));
    CHECK(second[0] == 0x0000FF00u);
    CHECK(first[0] == 0u);
}

TEST_CASE("a shape clips against the size of its target") {
    std::vector<uint32_t> wide(3 * 41, 0xA5A5A5A5u);
    const PixelTarget wideTarget{wide.data(), 3, 2};
    FillShape(wideTarget, 0.0, 0.0, 40.0, 1.0,
        [](double, double) { return -1.0; }, Solid(Rgb{0, 0, 255}));
    CHECK(wide[0] == 0x000000FFu);
    CHECK(wide[2] == 0x000000FFu);
    CHECK(wide[3] == 0xA5A5A5A5u);
    CHECK(wide[6] == 0xA5A5A5A5u);

    std::vector<uint32_t> tall(3 * 41, 0xA5A5A5A5u);
    const PixelTarget tallTarget{tall.data(), 3, 2};
    FillShape(tallTarget, 0.0, 0.0, 1.0, 40.0,
        [](double, double) { return -1.0; }, Solid(Rgb{0, 0, 255}));
    CHECK(tall[0] == 0x000000FFu);
    CHECK(tall[3] == 0x000000FFu);
    CHECK(tall[1] == 0xA5A5A5A5u);
    CHECK(tall[6] == 0xA5A5A5A5u);
}
