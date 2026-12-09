#include "TestFixtures.h"

TEST_CASE("the compositor reports the frames it presents") {
    MainPanelCompositor compositor{PanelTextures{}};
    MainPanelRequest request;

    const PanelFrames combined = compositor.Render(request);
    CHECK(combined.main.Active());
    CHECK(combined.main.Updated());
    CHECK_FALSE(combined.gCard.Active());
    CHECK(combined.main.WindowWidth() > combined.main.PanelWidth());
    CHECK(combined.main.WindowHeight() > combined.main.PanelHeight());
    CHECK(combined.main.Pixels() != nullptr);
    CHECK(combined.main.Dc() != nullptr);

    request.gMeterSeparate = true;
    const PanelFrames separated = compositor.Render(request);
    CHECK(separated.main.Updated());
    CHECK(separated.main.PanelWidth() < combined.main.PanelWidth());
    CHECK(separated.gCard.Active());
    CHECK(separated.gCard.Updated());
    CHECK(separated.gCard.PanelWidth() < combined.main.PanelWidth());
    CHECK(separated.gCard.PanelHeight() == combined.main.PanelHeight());
    CHECK(separated.gCard.WindowWidth() > separated.gCard.PanelWidth());
    CHECK(separated.gCard.WindowHeight() > separated.gCard.PanelHeight());
    CHECK(separated.gCard.Pixels() != nullptr);
    CHECK(separated.gCard.Dc() != nullptr);

    request.gMeterSeparate = false;
    request.showGMeter = false;
    const PanelFrames hidden = compositor.Render(request);
    CHECK(hidden.main.Updated());
    CHECK_FALSE(hidden.gCard.Active());
    CHECK(hidden.main.PanelWidth() < combined.main.PanelWidth());
    CHECK(hidden.main.PanelHeight() == combined.main.PanelHeight());

    const PanelFrames hiddenRepeat = compositor.Render(request);
    CHECK_FALSE(hiddenRepeat.main.Updated());

    request.showGMeter = true;
    request.gMeterDisplayMode = GMeterDisplayMode::Classic;
    const PanelFrames classic = compositor.Render(request);
    request.gMeterDisplayMode = GMeterDisplayMode::Compact;
    const PanelFrames compact = compositor.Render(request);
    request.gMeterDisplayMode = GMeterDisplayMode::Detailed;
    const PanelFrames detailed = compositor.Render(request);
    CHECK(hidden.main.PanelWidth() < classic.main.PanelWidth());
    CHECK(classic.main.PanelWidth() < compact.main.PanelWidth());
    CHECK(compact.main.PanelWidth() < detailed.main.PanelWidth());
    CHECK(classic.main.PanelHeight() == detailed.main.PanelHeight());

    request.gMeterSeparate = true;
    request.gMeterDisplayMode = GMeterDisplayMode::Classic;
    const PanelFrames separatedCardClassic = compositor.Render(request);
    request.gMeterDisplayMode = GMeterDisplayMode::Compact;
    const PanelFrames separatedCardCompact = compositor.Render(request);
    request.gMeterDisplayMode = GMeterDisplayMode::Detailed;
    const PanelFrames separatedCardDetailed = compositor.Render(request);
    CHECK(separatedCardClassic.gCard.Active());
    CHECK(separatedCardClassic.gCard.PanelWidth() < separatedCardCompact.gCard.PanelWidth());
    CHECK(separatedCardCompact.gCard.PanelWidth() < separatedCardDetailed.gCard.PanelWidth());
    CHECK(separatedCardDetailed.gCard.PanelWidth() < detailed.main.PanelWidth());
    CHECK(separatedCardDetailed.main.PanelWidth() == separatedCardClassic.main.PanelWidth());
    CHECK(separatedCardDetailed.main.PanelWidth() == separated.main.PanelWidth());
}

TEST_CASE("every composited pixel stays premultiplied") {
    MainPanelCompositor compositor{PanelTextures{}};
    MainPanelRequest request;

    const PanelFrames combined = compositor.Render(request);
    CHECK(IsPremultiplied(combined.main));
    CHECK(AlphaOf(PanelPixel(combined.main, combined.main.PanelWidth() / 2,
        combined.main.PanelHeight() / 2)) == 255);

    request.lightTheme = true;
    const PanelFrames light = compositor.Render(request);
    CHECK(IsPremultiplied(light.main));
    CHECK(AlphaOf(PanelPixel(light.main, light.main.PanelWidth() / 2,
        light.main.PanelHeight() / 2)) == 255);

    request.lightTheme = false;
    request.gMeterSeparate = true;
    request.gForce.available = true;
    request.gForce.bodyG = Vec2{-0.4f, 0.2f};
    request.gForce.magnitude = 0.45;
    request.gForce.peak = 0.6;
    request.gForce.trail = {Vec2{0.0f, 0.0f}, Vec2{-0.4f, 0.2f}};
    const PanelFrames separated = compositor.Render(request);
    CHECK(IsPremultiplied(separated.main));
    CHECK(IsPremultiplied(separated.gCard));
    CHECK(AlphaOf(PanelPixel(separated.main, separated.main.PanelWidth() / 2,
        separated.main.PanelHeight() / 2)) == 255);
    CHECK(AlphaOf(PanelPixel(separated.gCard, separated.gCard.PanelWidth() / 2,
        separated.gCard.PanelHeight() / 2)) == 255);

    request.showGMeter = false;
    const PanelFrames hidden = compositor.Render(request);
    CHECK(IsPremultiplied(hidden.main));
    CHECK(AlphaOf(PanelPixel(hidden.main, hidden.main.PanelWidth() / 2,
        hidden.main.PanelHeight() / 2)) == 255);
}

TEST_CASE("repeated composition does not compound premultiplication") {
    MainPanelCompositor compositor{PanelTextures{}};
    MainPanelRequest request;
    request.gForce.available = true;
    request.gForce.bodyG = Vec2{0.3f, -0.2f};
    request.gForce.magnitude = 0.36;
    request.gForce.peak = 0.5;
    request.gForce.trail = {Vec2{0.0f, 0.0f}, Vec2{0.3f, -0.2f}};
    request.glow = GlowLevels{0.4, 0.0, 0.0, 0.6};

    const PanelFrames first = compositor.Render(request);
    const PixelSnapshot before(first.main);
    const PanelFrames second = compositor.Render(request);
    CHECK(SamePixels(before, second.main));
    CHECK(IsPremultiplied(second.main));

    request.gMeterSeparate = true;
    const PanelFrames third = compositor.Render(request);
    const PixelSnapshot cardBefore(third.gCard);
    const PanelFrames fourth = compositor.Render(request);
    CHECK(SamePixels(cardBefore, fourth.gCard));
    CHECK(IsPremultiplied(fourth.gCard));
}

TEST_CASE("the panel glow tints the outer margin only while it is lit") {
    MainPanelCompositor compositor{PanelTextures{}};
    MainPanelRequest request;
    const PanelFrames dark = compositor.Render(request);
    CHECK(MeasureMargin(dark.main, 0, dark.main.WindowWidth()).visible == 0);

    request.glow = GlowLevels{0.0, 0.0, 1.0, 0.0};
    const PanelFrames lit = compositor.Render(request);
    const MarginMeasure margins = MeasureMargin(lit.main, 0, lit.main.WindowWidth());
    CHECK(margins.visible > 0);
    CHECK(margins.tinted > 0);

    request.glow = GlowLevels{};
    const PanelFrames unlit = compositor.Render(request);
    CHECK(MeasureMargin(unlit.main, 0, unlit.main.WindowWidth()).visible == 0);
}

TEST_CASE("drag mode marks the panel rim with the accent colour") {
    MainPanelCompositor compositor{PanelTextures{}};
    for (const bool light : {false, true}) {
        MainPanelRequest request;
        request.lightTheme = light;
        const PanelFrames still = compositor.Render(request);
        const PanelRegion rim{0, 0, still.main.PanelWidth(), RimClearance / 2};
        const PixelSnapshot stillPixels(still.main);
        const int stillAccent = MaxBlueOverRed(still.main, rim);

        request.dragMode = true;
        const PanelFrames dragging = compositor.Render(request);
        CHECK(ChangedPixels(stillPixels, dragging.main, rim) > 0);
        CHECK(ChangedPixels(stillPixels, dragging.main, PanelInterior(dragging.main)) == 0);
        CHECK(MaxBlueOverRed(dragging.main, rim) > stillAccent + 40);
    }
}

TEST_CASE("a light theme panel casts a shadow below the panel") {
    MainPanelCompositor compositor{PanelTextures{}};
    MainPanelRequest request;
    request.lightTheme = true;
    request.gMeterSeparate = true;
    const PanelFrames light = compositor.Render(request);
    REQUIRE(light.main.Active());
    REQUIRE(light.gCard.Active());

    auto checkLightShadow = [](const SurfaceFrame& frame) {
        CHECK(VisibleIn(frame, BelowPanel(frame)) > 0);
        CHECK(MaxAlphaIn(frame, BelowPanel(frame)) < 255);
        const int cx = frame.WindowWidth() / 2;
        constexpr int panelTop = kWindowMargin;
        const int panelBottom = kWindowMargin + frame.PanelHeight();
        const uint32_t* pixels = frame.Pixels();
        REQUIRE(pixels != nullptr);
        const int nearBelow = AlphaOf(pixels[PixelIndex(cx, panelBottom + 1, frame.WindowWidth())]);
        const int farBelow = AlphaOf(pixels[PixelIndex(cx, panelBottom + 8, frame.WindowWidth())]);
        const int above = AlphaOf(pixels[PixelIndex(cx, panelTop - 2, frame.WindowWidth())]);
        const int topBoundary = AlphaOf(pixels[PixelIndex(cx, 0, frame.WindowWidth())]);
        const int bottomBoundary = AlphaOf(pixels[PixelIndex(cx, frame.WindowHeight() - 1, frame.WindowWidth())]);
        CHECK(nearBelow > above);
        CHECK(farBelow > 0);
        CHECK(nearBelow > farBelow);
        CHECK(topBoundary == 0);
        CHECK(bottomBoundary == 0);
        for (int y = 0; y < frame.WindowHeight(); ++y) {
            for (int x = 0; x < frame.WindowWidth(); ++x) {
                const uint32_t p = pixels[PixelIndex(x, y, frame.WindowWidth())];
                const int a = AlphaOf(p);
                CHECK(RedOf(p) <= a);
                CHECK(GreenOf(p) <= a);
                CHECK(BlueOf(p) <= a);
            }
        }
    };
    checkLightShadow(light.main);
    checkLightShadow(light.gCard);

    request.lightTheme = false;
    const PanelFrames dark = compositor.Render(request);
    CHECK(VisibleIn(dark.main, BelowPanel(dark.main)) == 0);
}

TEST_CASE("light theme renders a staggered micro-dot surface on main panel and g-meter card") {
    constexpr int ContrastFloor = 3;
    constexpr int DesignDotPitch = 8;
    MainPanelCompositor compositor{PanelTextures{}};
    MainPanelRequest request;
    request.lightTheme = true;
    request.gMeterSeparate = true;
    const PanelFrames frames = compositor.Render(request);
    REQUIRE(frames.main.Active());
    REQUIRE(frames.gCard.Active());

    auto checkMicroDotSurface = [&](const SurfaceFrame& frame) {
        const uint32_t modePixel = ModePanelPixel(frame, InsideRim(frame));
        const int modeSum = BrightnessOf(modePixel);
        const PanelRegion strip = FindClearInteriorStrip(frame, StripSampleWidth, StripSampleHeight);
        const int period = HorizontalRepeat(frame, strip);
        CHECK(period == DesignDotPitch);
        if (period < 2) return;
        CHECK(RepeatsVertically(frame, strip, period));
        int minSum = 255 * 3;
        int maxSum = 0;
        int modeCount = 0;
        for (int y = strip.top; y < strip.bottom; ++y) {
            for (int x = strip.left; x < strip.right; ++x) {
                const uint32_t p = PanelPixel(frame, x, y);
                REQUIRE(AlphaOf(p) == 255);
                const int sum = BrightnessOf(p);
                minSum = std::min(minSum, sum);
                maxSum = std::max(maxSum, sum);
                if (p == modePixel) ++modeCount;
            }
        }
        CHECK(modeCount > 0);
        CHECK(minSum < modeSum);
        CHECK(maxSum > modeSum);
        CHECK(maxSum - minSum >= ContrastFloor);
    };

    checkMicroDotSurface(frames.main);
    checkMicroDotSurface(frames.gCard);
}

TEST_CASE("light theme renders a white outer rim and top inner highlight while preserving drag rim and panel glow") {
    MainPanelCompositor compositor{PanelTextures{}};
    MainPanelRequest request;
    request.lightTheme = true;
    request.gMeterSeparate = true;
    const PanelFrames normal = compositor.Render(request);
    REQUIRE(normal.main.Active());
    REQUIRE(normal.gCard.Active());

    auto checkWhiteRimAndTopHighlight = [&](const SurfaceFrame& frame) {
        const PanelRegion interior = PanelInterior(frame);
        const int baselineBrightness = BrightnessOf(ModePanelPixel(frame, interior));
        const int bottomInnerY = frame.PanelHeight() - 2;
        for (int x = interior.left; x < interior.right; ++x) {
            const uint32_t outerRim = PanelPixel(frame, x, 0);
            const uint32_t topInner = PanelPixel(frame, x, 1);
            const uint32_t bottomInner = PanelPixel(frame, x, bottomInnerY);
            CHECK(BrightnessOf(outerRim) > baselineBrightness);
            CHECK(BrightnessOf(topInner) > baselineBrightness);
            CHECK(BrightnessOf(topInner) > BrightnessOf(bottomInner));
        }
    };
    checkWhiteRimAndTopHighlight(normal.main);
    checkWhiteRimAndTopHighlight(normal.gCard);

    const PixelSnapshot normalMainPixels(normal.main);
    const PixelSnapshot normalCardPixels(normal.gCard);
    const PanelRegion dragRimRegion{0, 0, normal.main.PanelWidth(), RimClearance / 2};
    const int normalRimBlueOverRed = MaxBlueOverRed(normal.main, dragRimRegion);

    request.dragMode = true;
    const PanelFrames dragging = compositor.Render(request);
    CHECK(ChangedPixels(normalMainPixels, dragging.main, PanelInterior(dragging.main)) == 0);
    CHECK(ChangedPixels(normalCardPixels, dragging.gCard, PanelInterior(dragging.gCard)) == 0);
    CHECK(MaxBlueOverRed(dragging.main, dragRimRegion) > normalRimBlueOverRed + 40);

    request.dragMode = false;
    request.glow = GlowLevels{0.8, 0.0, 0.8, 0.0};
    const PanelFrames lit = compositor.Render(request);
    CHECK(MeasureMargin(lit.main, 0, lit.main.WindowWidth()).visible > 0);
    CHECK(MeasureMargin(lit.gCard, 0, lit.gCard.WindowWidth()).visible > 0);
}

TEST_CASE("the separated card updates only for a new g force reading") {
    MainPanelCompositor compositor{PanelTextures{}};
    MainPanelRequest request;
    request.gMeterSeparate = true;
    request.gForce.available = true;
    request.gForce.magnitude = 0.2;
    request.gForce.peak = 0.3;
    request.gForce.trail = {Vec2{0.1f, 0.0f}};

    const PanelFrames first = compositor.Render(request);
    CHECK(first.main.Updated());
    CHECK(first.gCard.Updated());

    const PanelFrames repeat = compositor.Render(request);
    CHECK_FALSE(repeat.main.Updated());
    CHECK_FALSE(repeat.gCard.Updated());

    request.gForce.magnitude = 0.35;
    request.gForce.trail.push_back(Vec2{0.2f, 0.1f});
    const PanelFrames reading = compositor.Render(request);
    CHECK_FALSE(reading.main.Updated());
    CHECK(reading.gCard.Updated());

    request.useMph = true;
    const PanelFrames units = compositor.Render(request);
    CHECK(units.main.Updated());
    CHECK(units.gCard.Updated());

    const PanelFrames settled = compositor.Render(request);
    CHECK_FALSE(settled.main.Updated());
    CHECK_FALSE(settled.gCard.Updated());

    request.glow = GlowLevels{0.0, 0.0, 0.4, 0.0};
    const PanelFrames glow = compositor.Render(request);
    CHECK(glow.main.Updated());
    CHECK(glow.gCard.Updated());

    request.glow = GlowLevels{};
    const PanelFrames unlit = compositor.Render(request);
    CHECK(unlit.main.Updated());
    CHECK(unlit.gCard.Updated());

    request.glow = GlowLevels{0.0, 0.0, 0.4, 0.0};
    const PanelFrames relit = compositor.Render(request);
    CHECK(relit.main.Updated());
    CHECK(relit.gCard.Updated());

    request.speedLimitMps = 25.0f;
    const PanelFrames limit = compositor.Render(request);
    CHECK(limit.main.Updated());
    CHECK(limit.gCard.Updated());

    request.lightTheme = true;
    const PanelFrames theme = compositor.Render(request);
    CHECK(theme.main.Updated());
    CHECK(theme.gCard.Updated());
}

TEST_CASE("a separated reading change leaves the main panel frame untouched") {
    MainPanelCompositor compositor{PanelTextures{}};
    MainPanelRequest request;
    request.gMeterSeparate = true;
    request.gForce.available = true;
    request.gForce.bodyG = Vec2{-0.3f, 0.1f};
    request.gForce.magnitude = 0.32;
    request.gForce.peak = 0.4;
    request.gForce.trail = {Vec2{0.0f, 0.0f}, Vec2{-0.3f, 0.1f}};

    const PanelFrames first = compositor.Render(request);
    CHECK(first.main.Updated());
    CHECK(first.gCard.Updated());
    const PixelSnapshot mainPixels(first.main);

    request.gForce.magnitude = 0.41;
    request.gForce.trail.push_back(Vec2{-0.35f, 0.12f});
    const PanelFrames reading = compositor.Render(request);
    CHECK_FALSE(reading.main.Updated());
    CHECK(reading.gCard.Updated());
    CHECK(SamePixels(mainPixels, reading.main));

    const PanelFrames replay = compositor.Render(request);
    CHECK_FALSE(replay.main.Updated());
    CHECK_FALSE(replay.gCard.Updated());
    CHECK(SamePixels(mainPixels, replay.main));
}

TEST_CASE("the combined panel updates for a new g force reading") {
    MainPanelCompositor compositor{PanelTextures{}};
    MainPanelRequest request;
    request.gForce.available = true;
    request.gForce.magnitude = 0.1;
    request.gForce.peak = 0.2;

    const PanelFrames first = compositor.Render(request);
    CHECK(first.main.Updated());
    const PixelSnapshot firstPixels(first.main);

    const PanelFrames repeat = compositor.Render(request);
    CHECK_FALSE(repeat.main.Updated());

    request.gForce.bodyG = Vec2{-0.3f, 0.1f};
    request.gForce.magnitude = 0.32;
    request.gForce.trail = {Vec2{0.0f, 0.0f}, Vec2{-0.3f, 0.1f}};
    const PanelFrames reading = compositor.Render(request);
    CHECK(reading.main.Updated());
    CHECK(ChangedPixels(firstPixels, reading.main, GMeterColumn(reading.main)) > 0);
    CHECK(ChangedPixels(firstPixels, reading.main, SpeedColumn(reading.main)) == 0);

    request.showGMeter = false;
    const PanelFrames hidden = compositor.Render(request);
    CHECK(hidden.main.Updated());

    const PanelFrames hiddenRepeat = compositor.Render(request);
    CHECK_FALSE(hiddenRepeat.main.Updated());
}

TEST_CASE("switching acceleration units updates the g meter") {
    MainPanelCompositor compositor{PanelTextures{}};
    MainPanelRequest request;
    request.gMeterSeparate = true;
    request.gForce.available = true;
    request.gForce.magnitude = 0.25;
    request.gForce.peak = 0.30;

    const PanelFrames first = compositor.Render(request);
    REQUIRE(first.main.Updated());
    REQUIRE(first.gCard.Updated());
    const PixelSnapshot mainPixels(first.main);
    const PixelSnapshot cardPixels(first.gCard);

    request.accelerationUnit = AccelerationUnit::MetersPerSecondSquared;
    const PanelFrames switched = compositor.Render(request);
    CHECK_FALSE(switched.main.Updated());
    CHECK(switched.gCard.Updated());
    CHECK(SamePixels(mainPixels, switched.main));
    CHECK_FALSE(SamePixels(cardPixels, switched.gCard));

    request.gMeterSeparate = false;
    const PanelFrames combined = compositor.Render(request);
    REQUIRE(combined.main.Updated());

    request.accelerationUnit = AccelerationUnit::G;
    const PanelFrames combinedSwitched = compositor.Render(request);
    CHECK(combinedSwitched.main.Updated());
}

TEST_CASE("switching g meter display mode updates the compositor across themes") {
    MainPanelCompositor compositor{PanelTextures{}};
    MainPanelRequest request;
    request.gForce.available = true;
    request.gForce.bodyG = Vec2{-0.16f, 0.06f};
    request.gForce.magnitude = 0.17;
    request.gForce.peak = 0.20;
    request.gForce.trail = {Vec2{0.0f, 0.0f}, Vec2{-0.16f, 0.06f}};

    for (const bool light : {false, true}) {
        request.lightTheme = light;
        request.gMeterSeparate = false;
        request.gMeterDisplayMode = GMeterDisplayMode::Classic;
        const PanelFrames classic = compositor.Render(request);
        CHECK(classic.main.Updated());
        CHECK(IsPremultiplied(classic.main));

        request.gMeterDisplayMode = GMeterDisplayMode::Compact;
        const PanelFrames compact = compositor.Render(request);
        CHECK(compact.main.Updated());
        CHECK(IsPremultiplied(compact.main));

        request.gMeterDisplayMode = GMeterDisplayMode::Detailed;
        const PanelFrames detailed = compositor.Render(request);
        CHECK(detailed.main.Updated());
        CHECK(IsPremultiplied(detailed.main));

        request.gMeterSeparate = true;
        request.gMeterDisplayMode = GMeterDisplayMode::Classic;
        const PanelFrames sepClassic = compositor.Render(request);
        CHECK(sepClassic.gCard.Updated());
        CHECK(IsPremultiplied(sepClassic.gCard));

        request.gMeterDisplayMode = GMeterDisplayMode::Compact;
        const PanelFrames sepCompact = compositor.Render(request);
        CHECK(sepCompact.gCard.Updated());
        CHECK(IsPremultiplied(sepCompact.gCard));

        request.gMeterDisplayMode = GMeterDisplayMode::Detailed;
        const PanelFrames sepDetailed = compositor.Render(request);
        CHECK(sepDetailed.gCard.Updated());
        CHECK(sepDetailed.gCard.PanelWidth() > sepClassic.gCard.PanelWidth());
        CHECK(sepDetailed.gCard.PanelWidth() > sepCompact.gCard.PanelWidth());
        CHECK(sepDetailed.gCard.WindowWidth() > sepDetailed.gCard.PanelWidth());
        CHECK(IsPremultiplied(sepDetailed.gCard));
    }
}

TEST_CASE("detailed mode resizes compositor frames cleanly across mode transitions") {
    MainPanelCompositor compositor{PanelTextures{}};
    MainPanelRequest request;
    request.gForce.available = true;
    request.gForce.bodyG = Vec2{-0.16f, 0.06f};
    request.gForce.magnitude = 0.17;
    request.gForce.peak = 0.20;
    request.gForce.trail = {Vec2{0.0f, 0.0f}, Vec2{-0.16f, 0.06f}};

    const PanelFrames classic = compositor.Render(request);
    CHECK(classic.main.WindowWidth() > classic.main.PanelWidth());
    CHECK(IsPremultiplied(classic.main));

    request.gMeterDisplayMode = GMeterDisplayMode::Detailed;
    const PanelFrames detailed = compositor.Render(request);
    CHECK(detailed.main.Updated());
    CHECK(detailed.main.PanelWidth() > classic.main.PanelWidth());
    CHECK(detailed.main.WindowWidth() > detailed.main.PanelWidth());
    CHECK(IsPremultiplied(detailed.main));

    const PixelSnapshot detailedBefore(detailed.main);
    const PanelFrames detailedRepeat = compositor.Render(request);
    CHECK_FALSE(detailedRepeat.main.Updated());
    CHECK(SamePixels(detailedBefore, detailedRepeat.main));

    request.gMeterDisplayMode = GMeterDisplayMode::Compact;
    const PanelFrames compact = compositor.Render(request);
    CHECK(compact.main.Updated());
    CHECK(compact.main.PanelWidth() > classic.main.PanelWidth());
    CHECK(compact.main.PanelWidth() < detailed.main.PanelWidth());
    CHECK(compact.main.WindowWidth() > compact.main.PanelWidth());
    CHECK(IsPremultiplied(compact.main));
}

TEST_CASE("detailed mode renders signed lateral and longitudinal bars around a shared centre") {
    MainPanelCompositor compositor{PanelTextures{}};
    for (const bool light : {false, true}) {
        MainPanelRequest request;
        request.lightTheme = light;
        request.gMeterDisplayMode = GMeterDisplayMode::Detailed;
        request.gForce.available = true;
        const PanelFrames empty = compositor.Render(request);
        const PanelRegion column = GMeterColumn(empty.main);
        const PanelRegion bars = BarSearch(empty.main);
        const PixelSnapshot emptyPixels(empty.main);

        request.gForce.bodyG = Vec2{0.5f, 0.5f};
        const PanelFrames rightward = compositor.Render(request);
        const std::vector<RowBand> bands = FilledBands(emptyPixels, rightward.main, bars);
        REQUIRE(bands.size() == 2);
        const RowBand latitudeBand = bands.front();
        const RowBand longitudinalBand = bands.back();
        CHECK(latitudeBand.bottom <= longitudinalBand.top);

        const ColumnSpan latitudeRight =
            WidestInkSpan(rightward.main, latitudeBand.MidRow(), column, IsLatitudeInk);
        const ColumnSpan longitudinalLeft =
            WidestInkSpan(rightward.main, longitudinalBand.MidRow(), column, IsLongitudinalInk);
        REQUIRE_FALSE(latitudeRight.Empty());
        REQUIRE_FALSE(longitudinalLeft.Empty());
        CHECK(latitudeRight.left > column.left);
        CHECK(latitudeRight.right < column.right - 1);
        CHECK(longitudinalLeft.left > column.left);
        CHECK(longitudinalLeft.right < column.right - 1);

        const PanelRegion belowBars{column.left, longitudinalBand.bottom, column.right,
            InsideRim(rightward.main).bottom};
        const ColumnSpan divided = WidestRowDifference(rightward.main, belowBars);
        CHECK_FALSE(divided.Empty());
        CHECK(divided.left < latitudeRight.left);
        CHECK(divided.Width() * 2 > latitudeRight.Width() + longitudinalLeft.Width());

        request.gForce.bodyG = Vec2{-0.5f, -0.5f};
        const PanelFrames leftward = compositor.Render(request);
        const ColumnSpan latitudeLeft =
            WidestInkSpan(leftward.main, latitudeBand.MidRow(), column, IsLatitudeInk);
        const ColumnSpan longitudinalRight =
            WidestInkSpan(leftward.main, longitudinalBand.MidRow(), column, IsLongitudinalInk);
        REQUIRE_FALSE(latitudeLeft.Empty());
        REQUIRE_FALSE(longitudinalRight.Empty());
        CHECK(latitudeLeft.right <= latitudeRight.left);
        CHECK(longitudinalRight.left >= longitudinalLeft.right);
        CHECK(std::abs(latitudeLeft.Width() - latitudeRight.Width()) <= 1);
        CHECK(std::abs(longitudinalLeft.Width() - longitudinalRight.Width()) <= 1);
        CHECK(std::abs(latitudeRight.left - longitudinalRight.left) <= 1);

        request.gForce.bodyG = Vec2{0.1f, 0.0f};
        const ColumnSpan gentle =
            WidestInkSpan(compositor.Render(request).main, latitudeBand.MidRow(), column, IsLatitudeInk);
        request.gForce.bodyG = Vec2{0.25f, 0.0f};
        const ColumnSpan moderate =
            WidestInkSpan(compositor.Render(request).main, latitudeBand.MidRow(), column, IsLatitudeInk);
        request.gForce.bodyG = Vec2{0.45f, 0.0f};
        const ColumnSpan strong =
            WidestInkSpan(compositor.Render(request).main, latitudeBand.MidRow(), column, IsLatitudeInk);
        REQUIRE_FALSE(gentle.Empty());
        REQUIRE_FALSE(moderate.Empty());
        REQUIRE_FALSE(strong.Empty());
        CHECK(gentle.Width() < moderate.Width());
        CHECK(moderate.Width() < strong.Width());
        CHECK(moderate.left >= latitudeRight.left - 1);
        CHECK(strong.right <= latitudeRight.right);

        request.gForce.bodyG = Vec2{0.8f, 0.0f};
        const ColumnSpan clamped =
            WidestInkSpan(compositor.Render(request).main, latitudeBand.MidRow(), column, IsLatitudeInk);
        CHECK(clamped.left == latitudeRight.left);
        CHECK(clamped.right == latitudeRight.right);

        request.gForce.bodyG = Vec2{0.25f, 0.25f};
        const PanelFrames inG = compositor.Render(request);
        const PixelSnapshot inGPixels(inG.main);
        const ColumnSpan latitudeInG = WidestInkSpan(inG.main, latitudeBand.MidRow(), column, IsLatitudeInk);
        const ColumnSpan longitudinalInG =
            WidestInkSpan(inG.main, longitudinalBand.MidRow(), column, IsLongitudinalInk);

        const PanelRegion aboveBars{column.left, column.top, column.right, latitudeBand.top};
        request.accelerationUnit = AccelerationUnit::MetersPerSecondSquared;
        const PanelFrames inMetric = compositor.Render(request);
        CHECK(ChangedPixels(inGPixels, inMetric.main, aboveBars) > 0);
        CHECK(ChangedPixels(inGPixels, inMetric.main, SpeedColumn(inMetric.main)) == 0);
        const ColumnSpan latitudeMetric =
            WidestInkSpan(inMetric.main, latitudeBand.MidRow(), column, IsLatitudeInk);
        const ColumnSpan longitudinalMetric =
            WidestInkSpan(inMetric.main, longitudinalBand.MidRow(), column, IsLongitudinalInk);
        CHECK(latitudeMetric.left == latitudeInG.left);
        CHECK(latitudeMetric.right == latitudeInG.right);
        CHECK(longitudinalMetric.left == longitudinalInG.left);
        CHECK(longitudinalMetric.right == longitudinalInG.right);
    }
}

TEST_CASE("the detailed centre tick is composited once") {
    MainPanelCompositor compositor{PanelTextures{}};
    for (const bool light : {false, true}) {
        MainPanelRequest request;
        request.lightTheme = light;
        request.gMeterDisplayMode = GMeterDisplayMode::Detailed;
        request.gForce.available = true;
        const PanelFrames empty = compositor.Render(request);
        const PanelRegion bars = BarSearch(empty.main);
        const PixelSnapshot emptyPixels(empty.main);

        request.gForce.bodyG = Vec2{0.5f, 0.0f};
        const PanelFrames filled = compositor.Render(request);
        const std::vector<RowBand> bands = FilledBands(emptyPixels, filled.main, bars);
        REQUIRE(bands.size() == 1);
        const RowBand band = bands.front();
        REQUIRE(band.top > InsideRim(filled.main).top);

        request.gForce.bodyG = Vec2{0.0f, 0.0f};
        const PanelFrames unfilled = compositor.Render(request);
        const uint32_t track = MedianRowColour(unfilled.main, band.MidRow(), bars);
        const int tickColumn = ColourDeparture(unfilled.main, band.MidRow(), bars, track);
        const uint32_t tick = PanelPixel(unfilled.main, tickColumn, band.MidRow());
        const uint32_t ink = CenterTickInk(light);
        REQUIRE(ColourDistance(tick, track) > 0);
        CHECK(ColourDistance(tick, track) * 2 < ColourDistance(ink, track));
    }
}

TEST_CASE("a negligible lateral reading renders without a signed zero") {
    MainPanelCompositor compositor{PanelTextures{}};
    for (const bool light : {false, true}) {
        MainPanelRequest request;
        request.lightTheme = light;
        request.gMeterDisplayMode = GMeterDisplayMode::Compact;
        request.gForce.available = true;
        request.gForce.bodyG = Vec2{0.001f, -0.4f};
        request.gForce.magnitude = 0.4;
        request.gForce.peak = 0.4;
        const PanelFrames positive = compositor.Render(request);
        const PixelSnapshot positivePixels(positive.main);
        const PixelBounds latitude = InkBounds(positive.main, ValueTailSearch(positive.main), IsLatitudeInk);
        REQUIRE_FALSE(latitude.Empty());

        request.gForce.bodyG = Vec2{-0.001f, -0.4f};
        const PanelFrames negative = compositor.Render(request);
        CHECK(PanelRegionsMatch(positivePixels, PixelSnapshot(negative.main), RegionOf(latitude)));
    }
}

TEST_CASE("the g meter dial renders identically in every display mode and theme") {
    MainPanelCompositor compositor{PanelTextures{}};
    for (const bool light : {false, true}) {
        MainPanelRequest request;
        request.lightTheme = light;
        request.gForce.available = true;
        request.gForce.magnitude = 0.12;
        request.gForce.peak = 0.12;
        request.gForce.trail = {Vec2{0.0f, 0.0f}, Vec2{-0.2f, 0.1f}};
        request.gMeterDisplayMode = GMeterDisplayMode::Classic;

        request.gForce.bodyG = Vec2{-0.25f, 0.18f};
        const PanelFrames classic = compositor.Render(request);
        const PixelSnapshot classicPixels(classic.main);
        const PanelRegion column = GMeterColumn(classic.main);

        request.gForce.bodyG = Vec2{0.25f, -0.18f};
        const PanelFrames shifted = compositor.Render(request);
        const PixelBounds sweep = ChangedBounds(classicPixels, shifted.main, column);
        REQUIRE_FALSE(sweep.Empty());
        const PanelRegion dial = RegionOf(sweep);

        request.gForce.bodyG = Vec2{-0.25f, 0.18f};
        for (const GMeterDisplayMode mode : {GMeterDisplayMode::Compact, GMeterDisplayMode::Detailed}) {
            CAPTURE(light);
            CAPTURE(static_cast<int>(mode));
            request.gMeterDisplayMode = mode;
            const PanelFrames frame = compositor.Render(request);
            CHECK(frame.main.PanelWidth() >= classic.main.PanelWidth());
            CHECK(ChangedPixels(classicPixels, frame.main, dial) == 0);
        }
    }
}

TEST_CASE("compact mode renders axis-coloured values in separate rows") {
    MainPanelCompositor compositor{PanelTextures{}};
    for (const bool light : {false, true}) {
        MainPanelRequest request;
        request.lightTheme = light;
        request.gMeterDisplayMode = GMeterDisplayMode::Compact;
        request.gForce.available = true;
        request.gForce.bodyG = Vec2{-0.16f, 0.06f};
        request.gForce.magnitude = 0.17;
        request.gForce.peak = 0.20;
        const PanelFrames frame = compositor.Render(request);
        const PanelRegion column = GMeterColumn(frame.main);
        const PanelRegion tail = ValueTailSearch(frame.main);
        const PixelSnapshot inG(frame.main);

        request.gForce.bodyG = Vec2{0.16f, -0.06f};
        const PanelFrames flipped = compositor.Render(request);
        const ValueRows rows = MeasureValueRows(inG, flipped.main, tail);
        REQUIRE(rows.bands.size() == 2);
        REQUIRE_FALSE(rows.latitude.Empty());
        REQUIRE_FALSE(rows.longitudinal.Empty());
        CHECK(rows.bands.front().bottom <= rows.bands.back().top);
        CHECK(rows.latitude.right < column.right - 1);
        CHECK(rows.longitudinal.right < column.right - 1);
        CHECK(std::abs(rows.latitude.right - rows.longitudinal.right) <= 2);
        CHECK(ChangedPixels(inG, flipped.main, column) > 0);

        request.gForce.bodyG = Vec2{-0.16f, 0.06f};
        request.accelerationUnit = AccelerationUnit::MetersPerSecondSquared;
        const PanelFrames inMetric = compositor.Render(request);
        const auto headerInk = [light](uint32_t p) { return HasTextInk(p, light); };
        const PanelRegion metricHeader = RegionOf(InkBounds(inMetric.main, HeaderSearch(inMetric.main), headerInk));
        REQUIRE(metricHeader.right > metricHeader.left);
        CHECK(ChangedPixels(inG, inMetric.main, metricHeader) > 0);
        CHECK(ChangedPixels(inG, inMetric.main, column) > 0);
        CHECK(ChangedPixels(inG, inMetric.main, SpeedColumn(inMetric.main)) == 0);
    }
}

TEST_CASE("compact mode renders every language header without overlap or clipping") {
    MainPanelCompositor compositor{PanelTextures{}};
    for (const bool light : {false, true}) {
        for (int language = 0; language < kLanguageCount; ++language) {
            MainPanelRequest request;
            request.lightTheme = light;
            request.language = language;
            request.gMeterDisplayMode = GMeterDisplayMode::Compact;
            request.accelerationUnit = AccelerationUnit::MetersPerSecondSquared;
            request.gForce.available = true;
            request.gForce.bodyG = Vec2{-1.5f, 1.5f};
            request.gForce.magnitude = 2.12;
            request.gForce.peak = 1.5;
            request.gForce.trail = {Vec2{0.0f, 0.0f}, Vec2{-1.5f, 1.5f}};
            const PanelFrames frame = compositor.Render(request);
            const auto headerInk = [light](uint32_t p) { return HasTextInk(p, light); };
            const PanelRegion header = HeaderSearch(frame.main);
            const PixelBounds titleAndPeak = InkBounds(frame.main, header, headerInk);
            REQUIRE_FALSE(titleAndPeak.Empty());
            CHECK(titleAndPeak.right < frame.main.PanelWidth() - 1);
            CHECK(WidestEmptyGap(frame.main, header, headerInk).Width() >= 2);

            const PanelRegion column = GMeterColumn(frame.main);
            const PanelRegion tail = ValueTailSearch(frame.main);
            const PixelSnapshot inMetric(frame.main);
            request.gForce.bodyG = Vec2{1.5f, -1.5f};
            const PanelFrames flipped = compositor.Render(request);
            const ValueRows rows = MeasureValueRows(inMetric, flipped.main, tail);
            REQUIRE(rows.bands.size() == 2);
            CHECK_FALSE(rows.latitude.Empty());
            CHECK_FALSE(rows.longitudinal.Empty());
            CHECK(rows.latitude.right < column.right - 1);
            CHECK(rows.longitudinal.right < column.right - 1);
        }
    }
}

TEST_CASE("the detached g meter card reproduces the combined panel column for column") {
    MainPanelCompositor compositor{PanelTextures{}};
    for (const GMeterDisplayMode mode :
        {GMeterDisplayMode::Classic, GMeterDisplayMode::Compact, GMeterDisplayMode::Detailed}) {
        for (const bool light : {false, true}) {
            MainPanelRequest request;
            request.lightTheme = light;
            request.gMeterDisplayMode = mode;
            request.gForce.available = true;
            request.gForce.bodyG = Vec2{0.2f, -0.1f};
            request.gForce.magnitude = 0.22;
            request.gForce.peak = 0.3;
            request.gForce.trail = {Vec2{0.0f, 0.0f}, Vec2{0.2f, -0.1f}};
            request.pedals = PedalInput{0.4f, 0.2f};
            const PanelFrames combined = compositor.Render(request);
            const PixelSnapshot combinedPixels(combined.main);

            request.gMeterSeparate = true;
            const PanelFrames separated = compositor.Render(request);
            REQUIRE(separated.gCard.Active());
            REQUIRE(separated.main.PanelWidth() < separated.gCard.PanelWidth());
            const int inset = CornerInset(separated.gCard);
            REQUIRE(inset > 0);
            CHECK(ParityMismatch(combinedPixels, separated.gCard, inset) == 0);
        }
    }
}

TEST_CASE("injected panel textures paint the background, dial bezel, and glow margin") {
    constexpr int CarbonShiftFloor = 60;

    MainPanelRequest request;
    MainPanelCompositor fallback{PanelTextures{}};
    const PanelFrames plain = fallback.Render(request);

    PanelTextures textures;
    textures.carbon = UniformTexture(Rgb{240, 240, 240});
    textures.metal = UniformTexture(Rgb{255, 255, 255});
    textures.diffuser = SplitTexture(plain.main.WindowWidth(), plain.main.WindowHeight(),
        Rgb{255, 255, 255}, Rgb{16, 16, 16});
    MainPanelCompositor textured{textures};
    const PanelFrames dressed = textured.Render(request);

    const PanelRegion interior = InsideRim(plain.main);
    CHECK(MeanPanelBrightness(dressed.main, interior) >
        MeanPanelBrightness(plain.main, interior) + CarbonShiftFloor);

    const PanelRegion band = PlateBrightRegion(plain.main);
    REQUIRE(band.right > band.left);
    PanelTextures brightMetal;
    brightMetal.metal = UniformTexture(Rgb{255, 255, 255});
    MainPanelCompositor withBrightMetal{brightMetal};
    PanelTextures darkMetal;
    darkMetal.metal = UniformTexture(Rgb{0, 0, 0});
    MainPanelCompositor withDarkMetal{darkMetal};
    const int plainBand = MeanPanelBrightness(plain.main, band);
    CHECK(MeanPanelBrightness(withDarkMetal.Render(request).main, band) < plainBand);
    CHECK(MeanPanelBrightness(withBrightMetal.Render(request).main, band) > plainBand);

    request.lightTheme = false;
    request.glow = GlowLevels{0.0, 0.0, 0.35, 0.35};
    const PanelFrames plainLit = fallback.Render(request);
    const PanelFrames dressedLit = textured.Render(request);
    const int half = plainLit.main.WindowWidth() / 2;
    const long long plainLeftGlow = MeasureMargin(plainLit.main, 0, half).alpha;
    const long long plainRightGlow = MeasureMargin(plainLit.main, half, plainLit.main.WindowWidth()).alpha;
    CHECK(plainLeftGlow > 0);
    CHECK(plainLeftGlow == plainRightGlow);
    const long long dressedLeftGlow = MeasureMargin(dressedLit.main, 0, half).alpha;
    const long long dressedRightGlow =
        MeasureMargin(dressedLit.main, half, dressedLit.main.WindowWidth()).alpha;
    CHECK(dressedLeftGlow > dressedRightGlow + dressedRightGlow / 4);
}

TEST_CASE("a texture whose buffer disagrees with its dimensions falls back to the solid colour") {
    Texture inconsistent;
    inconsistent.width = 8;
    inconsistent.height = 8;
    inconsistent.pixels.assign(128, Pack(Rgb{255, 0, 255}));
    PanelTextures textures;
    textures.carbon = inconsistent;
    textures.metal = inconsistent;
    textures.diffuser = inconsistent;

    MainPanelCompositor fallback{PanelTextures{}};
    MainPanelCompositor dressed{textures};
    for (const bool light : {false, true}) {
        CAPTURE(light);
        MainPanelRequest request;
        request.lightTheme = light;
        request.gForce.available = true;
        request.gForce.magnitude = 0.2;
        request.gForce.peak = 0.3;
        const PanelFrames plain = fallback.Render(request);
        const PixelSnapshot plainPixels(plain.main);
        const PanelFrames shown = dressed.Render(request);
        CHECK(SamePixels(plainPixels, shown.main));
    }
}

TEST_CASE("the comfort tiers reach the dial marker and the classic value text") {
    MainPanelCompositor compositor{PanelTextures{}};
    const auto render = [&compositor](bool light, Vec2 bodyG, double magnitude) {
        MainPanelRequest request;
        request.lightTheme = light;
        request.gForce.available = true;
        request.gForce.bodyG = bodyG;
        request.gForce.magnitude = magnitude;
        request.gForce.peak = magnitude;
        return compositor.Render(request);
    };

    struct TierCase {
        double magnitude;
        ComfortTier tier;
    };
    const TierCase cases[] = {{0.10, ComfortTier::Green}, {0.22, ComfortTier::Yellow}, {0.45, ComfortTier::Red}};
    for (const bool light : {false, true}) {
        CAPTURE(light);
        const Vec2 markerAt{0.10f, -0.08f};
        const PanelFrames here = render(light, markerAt, cases[0].magnitude);
        const PixelSnapshot herePixels(here.main);
        const PanelRegion column = GMeterColumn(here.main);
        const PanelFrames elsewhere = render(light, Vec2{-0.10f, 0.08f}, cases[0].magnitude);
        const PixelBounds sweep = ChangedBounds(herePixels, elsewhere.main, column);
        REQUIRE_FALSE(sweep.Empty());
        const PanelRegion marker = RegionOf(sweep);
        const PanelRegion text{marker.right, column.top, column.right, column.bottom};

        const PanelFrames gentle = render(light, markerAt, cases[0].magnitude);
        const PixelSnapshot gentlePixels(gentle.main);
        const PanelFrames harsh = render(light, markerAt, cases[2].magnitude);
        const std::vector<RowBand> valueBands = ChangedRowBands(gentlePixels, harsh.main, text);
        REQUIRE(valueBands.size() == 2);

        for (const TierCase& sample : cases) {
            CAPTURE(sample.magnitude);
            const PanelFrames frame = render(light, markerAt, sample.magnitude);
            CHECK(RepresentativeComfortTier(frame.main, marker) == sample.tier);
            CHECK(RepresentativeComfortTier(frame.main,
                PanelRegion{text.left, valueBands.front().top, text.right, valueBands.front().bottom}) ==
                sample.tier);
            CHECK(RepresentativeComfortTier(frame.main,
                PanelRegion{text.left, valueBands.back().top, text.right, valueBands.back().bottom}) ==
                sample.tier);
        }
    }
}

TEST_CASE("the speed limit sign renders absent, two digit, and three digit limits in both speed units") {
    MainPanelCompositor compositor{PanelTextures{}};
    struct SignReading {
        SignText text;
        int digits = 0;
    };
    auto renderSign = [&compositor](std::optional<float> limit, bool useMph) {
        MainPanelRequest request;
        request.speedLimitMps = limit;
        request.useMph = useMph;
        return compositor.Render(request);
    };
    auto readSign = [&](std::optional<float> limit, bool useMph) {
        const PanelFrames frames = renderSign(limit, useMph);
        SignReading reading;
        reading.text = MeasureSignText(frames.main);
        reading.digits = SignDigitGroups(frames.main, reading.text);
        return reading;
    };

    const PixelSnapshot absentKmh(renderSign(std::nullopt, false).main);
    const PixelSnapshot absentMph(renderSign(std::nullopt, true).main);
    const SignText absentText = MeasureSignText(renderSign(std::nullopt, false).main);
    REQUIRE(absentText.Rendered());
    CHECK(absentText.Centred());
    CHECK(PanelRegionsMatch(absentKmh, absentMph, RegionOf(absentText.ink)));

    for (const std::optional<float> limit : {std::optional<float>{20.0f}, std::optional<float>{34.0f},
             std::optional<float>{50.0f}}) {
        for (const bool useMph : {false, true}) {
            CAPTURE(limit);
            CAPTURE(useMph);
            const SignReading reading = readSign(limit, useMph);
            CHECK(reading.text.FitsInsideFace());
            CHECK(reading.text.Centred());
            CHECK(reading.text.ink.top >= reading.text.disc.top);
            CHECK(reading.text.ink.bottom <= reading.text.disc.bottom);
            CHECK(reading.digits >= 2);
            const PixelSnapshot shown(renderSign(limit, useMph).main);
            CHECK_FALSE(PanelRegionsMatch(useMph ? absentMph : absentKmh, shown, RegionOf(reading.text.ink)));
        }
    }

    const SignReading twoDigitKmh = readSign(20.0f, false);
    const SignReading threeDigitKmh = readSign(34.0f, false);
    const SignReading twoDigitMph = readSign(34.0f, true);
    const SignReading threeDigitMph = readSign(50.0f, true);
    CHECK(twoDigitKmh.digits == 2);
    CHECK(threeDigitKmh.digits == 3);
    CHECK(twoDigitMph.digits == 2);
    CHECK(threeDigitMph.digits == 3);
    CHECK(threeDigitKmh.text.Width() > twoDigitKmh.text.Width());
    CHECK(threeDigitKmh.text.Height() < twoDigitKmh.text.Height());
    CHECK(threeDigitMph.text.Height() < twoDigitMph.text.Height());

    const SignReading thirtyFourKmh = readSign(34.0f, false);
    const SignReading thirtyFourMph = readSign(34.0f, true);
    CHECK(thirtyFourKmh.digits > thirtyFourMph.digits);

    MainPanelCompositor kmhCompositor{PanelTextures{}};
    MainPanelCompositor mphCompositor{PanelTextures{}};
    MainPanelRequest kmhRequest;
    kmhRequest.speedLimitMps = 18.6f;
    MainPanelRequest mphRequest;
    mphRequest.speedLimitMps = 30.0f;
    mphRequest.useMph = true;
    const PanelFrames sixtySevenKmh = kmhCompositor.Render(kmhRequest);
    const PanelFrames sixtySevenMph = mphCompositor.Render(mphRequest);
    REQUIRE(sixtySevenKmh.main.PanelWidth() == sixtySevenMph.main.PanelWidth());
    const PixelSnapshot kmhPixels(sixtySevenKmh.main);
    const PixelSnapshot mphPixels(sixtySevenMph.main);
    const SignText sixtySeven = MeasureSignText(sixtySevenKmh.main);
    CHECK(SignDigitGroups(sixtySevenKmh.main, sixtySeven) == 2);
    CHECK(PanelRegionsMatch(kmhPixels, mphPixels, RegionOf(sixtySeven.ink)));
    CHECK_FALSE(PanelRegionsMatch(kmhPixels, mphPixels, SpeedUnitBand(sixtySevenKmh.main)));
}

TEST_CASE("the combined main panel has no vertical divider between the speed and g meter columns") {
    MainPanelCompositor compositor{PanelTextures{}};
    MainPanelRequest request;
    request.gForce.available = true;
    request.gForce.bodyG = Vec2{-0.2f, 0.15f};
    request.gForce.magnitude = 0.25;
    request.gForce.peak = 0.35;
    request.gForce.trail = {Vec2{0.0f, 0.0f}, Vec2{-0.2f, 0.15f}};

    for (const bool light : {false, true}) {
        request.lightTheme = light;
        const PanelFrames combined = compositor.Render(request);
        REQUIRE(combined.main.Updated());
        const PanelRegion clearStrip = FindClearInteriorStrip(combined.main, 24, 10);
        const int baselineStep = MaxHorizontalStep(combined.main, clearStrip);
        int widestGap = 0;
        for (int y = RimClearance; y < combined.main.PanelHeight() - RimClearance; ++y) {
            const uint32_t seam = PanelPixel(combined.main, kSpeedColumnWidth, y);
            widestGap = std::max(widestGap,
                std::max(ChannelGap(seam, PanelPixel(combined.main, kSpeedColumnWidth - 1, y)),
                    ChannelGap(seam, PanelPixel(combined.main, kSpeedColumnWidth + 1, y))));
        }
        CHECK(widestGap <= baselineStep);
    }
}

namespace {

class TemporaryLogFile {
public:
    explicit TemporaryLogFile(const wchar_t* name) : file(name) {}

    const std::wstring& Path() const { return file.Path(); }

    void Append(const std::string& text) const { Append(std::vector<std::string>{text}); }
    void Replace(const std::string& text) const { Replace(std::vector<std::string>{text}); }
    void Append(const std::vector<std::string>& segments) const { Write(segments, OPEN_ALWAYS, FILE_APPEND_DATA); }
    void Replace(const std::vector<std::string>& segments) const { Write(segments, CREATE_ALWAYS, GENERIC_WRITE); }

private:
    void Write(const std::vector<std::string>& segments, DWORD disposition, DWORD access) const {
        HANDLE handle = CreateFileW(Path().c_str(), access, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            nullptr, disposition, FILE_ATTRIBUTE_NORMAL, nullptr);
        REQUIRE(handle != INVALID_HANDLE_VALUE);
        for (const std::string& segment : segments) {
            REQUIRE(segment.size() <= static_cast<size_t>(MAXDWORD));
            const DWORD expected = static_cast<DWORD>(segment.size());
            DWORD written = 0;
            const BOOL wrote = WriteFile(handle, segment.data(), expected, &written, nullptr);
            REQUIRE(wrote != FALSE);
            REQUIRE(written == expected);
        }
        const BOOL closed = CloseHandle(handle);
        REQUIRE(closed != FALSE);
    }

    TemporaryFile file;
};

constexpr size_t kSpecLogReadSizeBytes = 1024u * 1024u;

const char* const kFillerLogText = "ambient walker traffic sample";

std::string FillerLog(size_t bytes) {
    const std::string sample(kFillerLogText);
    std::string out;
    out.reserve(bytes);
    while (out.size() < bytes) {
        const size_t remaining = bytes - out.size();
        const size_t content = remaining > 1 ? std::min(remaining - 1, sample.size()) : 0;
        out.append(sample.data(), content);
        out.push_back('\n');
    }
    return out;
}

}

TEST_CASE("game log watcher follows walker enter and exit lines") {
    const TemporaryLogFile log(L"HaulETA_test_gamelog_onfoot.log");
    REQUIRE_FALSE(log.Path().empty());
    log.Replace("");
    GameLogWatcher watcher(AtPath(log.Path()));

    watcher.Poll();
    CHECK_FALSE(watcher.OnFoot());

    log.Append("[TMRealWalk] [walker] enter at world 12.5\n");
    watcher.Poll();
    CHECK(watcher.OnFoot());

    log.Append("[TMRealWalk] unrelated walker line\n");
    watcher.Poll();
    CHECK(watcher.OnFoot());

    log.Append("[TMRealWalk] [walker] exit at world 12.5\n");
    watcher.Poll();
    CHECK_FALSE(watcher.OnFoot());
}

TEST_CASE("game log watcher ignores walker lines that lack the mod prefix") {
    const TemporaryLogFile log(L"HaulETA_test_gamelog_prefix.log");
    log.Replace("");
    GameLogWatcher watcher(AtPath(log.Path()));

    watcher.Poll();
    REQUIRE_FALSE(watcher.OnFoot());

    log.Append("[walker] enter at world 2.5\n");
    watcher.Poll();
    CHECK_FALSE(watcher.OnFoot());

    log.Append("[TMRealWalk] unrelated walker line with [walker] enter at world 2.5\n");
    watcher.Poll();
    CHECK(watcher.OnFoot());

    log.Append("[walker] exit at world 2.5\n");
    watcher.Poll();
    CHECK(watcher.OnFoot());
}

TEST_CASE("game log watcher reassembles walker lines split across writes") {
    const TemporaryLogFile log(L"HaulETA_test_gamelog_split.log");
    log.Replace("");
    GameLogWatcher watcher(AtPath(log.Path()));

    log.Append("[TMRealWalk] [walker] ent");
    watcher.Poll();
    CHECK_FALSE(watcher.OnFoot());

    log.Append("er at world 4.5\n");
    watcher.Poll();
    CHECK(watcher.OnFoot());

    log.Append("[TMRealWalk] [walker] ex");
    watcher.Poll();
    CHECK(watcher.OnFoot());

    log.Append("it at world 4.5\n");
    watcher.Poll();
    CHECK_FALSE(watcher.OnFoot());
}

TEST_CASE("game log watcher resets on-foot state when the log is truncated") {
    const TemporaryLogFile log(L"HaulETA_test_gamelog_truncate.log");
    log.Replace("");
    GameLogWatcher watcher(AtPath(log.Path()));

    log.Append("[TMRealWalk] [walker] enter at world 7.25\n");
    watcher.Poll();
    REQUIRE(watcher.OnFoot());

    log.Append("[TMRealWalk] [walker] ent");
    watcher.Poll();
    REQUIRE(watcher.OnFoot());

    log.Replace("tail\n");
    watcher.Poll();
    CHECK_FALSE(watcher.OnFoot());

    log.Append("[TMRealWalk] [walker] enter at world 8\n");
    watcher.Poll();
    CHECK(watcher.OnFoot());
}

TEST_CASE("game log watcher discards a partial line when the game restarts the log") {
    const TemporaryLogFile log(L"HaulETA_test_gamelog_partial.log");
    log.Replace("");
    GameLogWatcher watcher(AtPath(log.Path()));

    log.Append("[TMRealWalk] [walker] ent");
    watcher.Poll();
    REQUIRE_FALSE(watcher.OnFoot());

    log.Replace("er at world 9\n");
    watcher.Poll();
    CHECK_FALSE(watcher.OnFoot());

    log.Append("[TMRealWalk] [walker] enter at world 9\n");
    watcher.Poll();
    CHECK(watcher.OnFoot());
}

TEST_CASE("game log watcher resolves an absent log path again on the next poll") {
    const TemporaryLogFile log(L"HaulETA_test_gamelog_lazy.log");
    log.Replace("");
    int resolutions = 0;
    GameLogWatcher watcher([&resolutions, &log] {
        ++resolutions;
        return resolutions < 3 ? std::wstring() : log.Path();
    });

    watcher.Poll();
    CHECK_FALSE(watcher.OnFoot());
    watcher.Poll();
    CHECK_FALSE(watcher.OnFoot());
    CHECK(resolutions == 2);

    log.Append("[TMRealWalk] [walker] enter at world 5\n");
    watcher.Poll();
    CHECK(watcher.OnFoot());
    CHECK(resolutions == 3);

    log.Append("[TMRealWalk] [walker] exit at world 5\n");
    watcher.Poll();
    CHECK_FALSE(watcher.OnFoot());
    CHECK(resolutions == 3);
}

TEST_CASE("game log watcher tolerates a log file that is absent or appears later") {
    const TemporaryLogFile log(L"HaulETA_test_gamelog_missing.log");
    REQUIRE_FALSE(log.Path().empty());

    GameLogWatcher watcher;
    watcher.Poll();
    CHECK_FALSE(watcher.OnFoot());

    watcher = GameLogWatcher(AtPath(log.Path()));
    watcher.Poll();
    watcher.Poll();
    CHECK_FALSE(watcher.OnFoot());

    log.Append("[TMRealWalk] [walker] enter at world 3\n");
    watcher.Poll();
    CHECK(watcher.OnFoot());
}

TEST_CASE("game log watcher moves its file handle and never copies it") {
    const TemporaryLogFile log(L"HaulETA_test_gamelog_move.log");
    log.Replace("[TMRealWalk] [walker] enter at world 1.5\n");
    GameLogWatcher watcher(AtPath(log.Path()));
    watcher.Poll();
    REQUIRE(watcher.OnFoot());

    GameLogWatcher moved(std::move(watcher));
    CHECK(moved.OnFoot());

    log.Append("[TMRealWalk] [walker] exit at world 1.5\n");
    moved.Poll();
    CHECK_FALSE(moved.OnFoot());

    CHECK_FALSE(std::is_copy_constructible_v<GameLogWatcher>);
    CHECK_FALSE(std::is_copy_assignable_v<GameLogWatcher>);
    CHECK(std::is_move_constructible_v<GameLogWatcher>);
    CHECK(std::is_move_assignable_v<GameLogWatcher>);
}

TEST_CASE("game log watcher reassembles a walker line split across the read chunk boundary") {
    const TemporaryLogFile log(L"HaulETA_test_gamelog_chunk.log");
    const std::string enterLine = "[TMRealWalk] [walker] enter at world 21.75\n";
    const std::string exitLine = "[TMRealWalk] [walker] exit at world 21.75\n";
    const size_t enterSplit = enterLine.size() / 2;
    const size_t exitSplit = exitLine.size() / 2;

    log.Replace({FillerLog(kSpecLogReadSizeBytes - enterSplit), enterLine.substr(0, enterSplit),
        enterLine.substr(enterSplit)});
    GameLogWatcher watcher(AtPath(log.Path()));
    REQUIRE_FALSE(watcher.OnFoot());

    watcher.Poll();
    CHECK(watcher.OnFoot());

    log.Append({FillerLog(kSpecLogReadSizeBytes - exitSplit), exitLine.substr(0, exitSplit),
        exitLine.substr(exitSplit)});
    watcher.Poll();
    CHECK_FALSE(watcher.OnFoot());
}

TEST_CASE("game log watcher discards an oversized partial line and keeps later walker lines") {
    const TemporaryLogFile log(L"HaulETA_test_gamelog_overflow.log");
    const std::string enterLine = "[TMRealWalk] [walker] enter at world 16.5\n";
    const std::string exitLine = "[TMRealWalk] [walker] exit at world 16.5\n";
    const std::string oversizedExitLine = std::string("[TMRealWalk] [walker] exit at world 16.5")
        + std::string(2 * kSpecLogReadSizeBytes, 'x') + "\n";
    const std::string walkerTraffic = "[TMRealWalk] [walker] crossing world 16.5\n";

    log.Replace(enterLine);
    GameLogWatcher watcher(AtPath(log.Path()));
    watcher.Poll();
    REQUIRE(watcher.OnFoot());

    log.Append({oversizedExitLine, walkerTraffic});
    watcher.Poll();
    CHECK(watcher.OnFoot());

    log.Append(exitLine);
    watcher.Poll();
    CHECK_FALSE(watcher.OnFoot());
}

TEST_CASE("game log watcher polling a moved-from watcher is a no-op") {
    const TemporaryLogFile log(L"HaulETA_test_gamelog_moved_from.log");
    const std::string enterLine = "[TMRealWalk] [walker] enter at world 6.5\n";
    const std::string exitLine = "[TMRealWalk] [walker] exit at world 6.5\n";
    log.Replace(enterLine);
    GameLogWatcher watcher(AtPath(log.Path()));
    watcher.Poll();
    REQUIRE(watcher.OnFoot());

    GameLogWatcher moved(std::move(watcher));
    REQUIRE(moved.OnFoot());

    log.Append(enterLine);
    watcher.Poll();
    const bool onFootBeforeMovedPoll = watcher.OnFoot();
    CHECK_FALSE(onFootBeforeMovedPoll);
    watcher.Poll();
    CHECK(watcher.OnFoot() == onFootBeforeMovedPoll);
    CHECK(moved.OnFoot());

    log.Append(exitLine);
    moved.Poll();
    CHECK_FALSE(moved.OnFoot());
}

namespace {

constexpr TelemetrySnapshot DrivingSnapshot() {
    TelemetrySnapshot snapshot;
    snapshot.driverActive = true;
    return snapshot;
}

constexpr TelemetrySnapshot LowBeamSnapshot() {
    TelemetrySnapshot snapshot = DrivingSnapshot();
    snapshot.lowBeam = true;
    return snapshot;
}

constexpr TelemetrySnapshot HighBeamSnapshot() {
    TelemetrySnapshot snapshot = DrivingSnapshot();
    snapshot.highBeam = true;
    return snapshot;
}

constexpr GameViewport ClientViewport() {
    GameViewport viewport;
    viewport.hasClient = true;
    viewport.left = 100;
    viewport.top = 50;
    viewport.width = 1000;
    viewport.height = 800;
    return viewport;
}

constexpr GameViewport MinimizedViewport() {
    GameViewport viewport = ClientViewport();
    viewport.hasClient = false;
    viewport.minimized = true;
    return viewport;
}

constexpr TelemetrySnapshot AcceleratedSnapshot(std::optional<Vec2> acceleration) {
    TelemetrySnapshot snapshot = DrivingSnapshot();
    snapshot.acceleration = acceleration;
    return snapshot;
}

OverlayController LiveController(const SettingsState& settings = SettingsState{}) {
    OverlayController controller;
    controller.Refresh(DrivingSnapshot(), settings, ClientViewport(), false, 0, true);
    return controller;
}

OverlayPlacement Placement(const OverlayActions& actions) {
    REQUIRE(actions.placement.has_value());
    return *actions.placement;
}

GlowLevels RenderedGlow(const OverlayActions& actions) {
    REQUIRE(actions.render.has_value());
    return actions.render->glow;
}

GlowLevels SettleGlow(OverlayController& controller, const TelemetrySnapshot& snapshot,
    const SettingsState& settings, long long& nowMs) {
    for (int step = 0; step < 200; ++step) {
        nowMs += 16;
        const OverlayActions actions = controller.StepGlow(snapshot, settings, nowMs);
        if (actions.glowTimer == TimerCommand::Stop) {
            REQUIRE(actions.render.has_value());
            return actions.render->glow;
        }
    }
    FAIL_CHECK("the panel glow did not reach its target within 200 frames");
    return GlowLevels{};
}

}

TEST_CASE("overlay controller shows the overlays only while driving is active and the view is unobstructed") {
    const SettingsState settings;
    const GameViewport viewport = ClientViewport();
    OverlayController controller;

    CHECK_FALSE(Placement(controller.Refresh(TelemetrySnapshot{}, settings, viewport, false, 0, true)).showMain);
    CHECK(Placement(controller.Refresh(DrivingSnapshot(), settings, viewport, false, 0, true)).showMain);
    CHECK_FALSE(Placement(controller.Refresh(DrivingSnapshot(), settings, viewport, true, 0, true)).showMain);
    CHECK_FALSE(Placement(controller.Refresh(DrivingSnapshot(), settings, MinimizedViewport(), false, 0, true)).showMain);
    CHECK(Placement(controller.Refresh(DrivingSnapshot(), settings, viewport, false, 0, true)).showMain);
}

TEST_CASE("drag mode keeps the overlays shown on foot without relocating them") {
    SettingsState settings;
    settings.position = WindowPosition{-500, 5000, true};
    const GameViewport viewport = ClientViewport();
    OverlayController controller;

    CHECK(Placement(controller.Refresh(DrivingSnapshot(), settings, viewport, false, 0, true)).place);
    const OverlayActions toggled = controller.ToggleDragMode(DrivingSnapshot(), settings, viewport, false, 0);
    REQUIRE(toggled.movable.has_value());
    CHECK(*toggled.movable);
    CHECK(controller.DragMode());

    const OverlayPlacement dragging = Placement(controller.Refresh(DrivingSnapshot(), settings, viewport, true, 0, true));
    CHECK(dragging.showMain);
    CHECK_FALSE(dragging.place);
    CHECK(dragging.mainX == -500);
    CHECK(dragging.mainY == 5000);
}

TEST_CASE("overlay controller shows the g meter card only when it is separated") {
    SettingsState settings;
    settings.gMeterSeparate = true;
    OverlayController controller;

    CHECK(Placement(controller.Refresh(DrivingSnapshot(), settings, ClientViewport(), false, 0, true)).showCard);

    settings.gMeterSeparate = false;
    CHECK_FALSE(Placement(controller.Refresh(DrivingSnapshot(), settings, ClientViewport(), false, 0, true)).showCard);
}

TEST_CASE("the refresh throttle holds the 250 ms cadence and suppresses a throttled refresh") {
    const SettingsState settings;
    const GameViewport viewport = ClientViewport();
    OverlayController controller;

    const OverlayActions first = controller.Refresh(DrivingSnapshot(), settings, viewport, false, 1000, false);
    REQUIRE(first.placement.has_value());

    const OverlayActions throttled = controller.Refresh(TelemetrySnapshot{}, settings, viewport, false, 1100, false);
    CHECK_FALSE(throttled.placement.has_value());
    CHECK_FALSE(throttled.render.has_value());

    CHECK_FALSE(controller.Refresh(DrivingSnapshot(), settings, viewport, false, 1249, false).placement.has_value());
    CHECK(controller.Refresh(DrivingSnapshot(), settings, viewport, false, 1250, false).placement.has_value());
    CHECK_FALSE(controller.Refresh(DrivingSnapshot(), settings, viewport, false, 1499, false).placement.has_value());
    CHECK(controller.Refresh(DrivingSnapshot(), settings, viewport, false, 1499, true).placement.has_value());
}

TEST_CASE("an active refresh repaints the panel while an inactive refresh does not") {
    const SettingsState settings;
    const GameViewport viewport = ClientViewport();
    OverlayController controller;

    CHECK_FALSE(controller.Refresh(TelemetrySnapshot{}, settings, viewport, false, 0, true).render.has_value());
    const OverlayActions live = controller.Refresh(DrivingSnapshot(), settings, viewport, false, 1000, true);
    REQUIRE(live.render.has_value());
    CHECK_FALSE(live.render->gForce.available);
    CHECK_FALSE(live.render->dragMode);
}

TEST_CASE("a repaint menu effect renders the panel without relayout") {
    const SettingsState settings;
    OverlayController controller = LiveController();

    const OverlayActions actions =
        controller.ApplyMenuEffect(OverlayEffect::Repaint, DrivingSnapshot(), settings, ClientViewport(), false, 1000);
    REQUIRE(actions.render.has_value());
    CHECK_FALSE(actions.placement.has_value());
}

TEST_CASE("a menu effect renders only while the overlays are live and keeps the retitle request") {
    const SettingsState settings;
    const GameViewport viewport = ClientViewport();

    const OverlayActions hiddenRepaint = OverlayController{}.ApplyMenuEffect(OverlayEffect::Repaint,
        TelemetrySnapshot{}, settings, viewport, false, 0);
    CHECK_FALSE(hiddenRepaint.render.has_value());

    const OverlayActions hiddenRetitle = OverlayController{}.ApplyMenuEffect(OverlayEffect::RetitleAndRepaint,
        TelemetrySnapshot{}, settings, viewport, false, 0);
    CHECK(hiddenRetitle.retitle);
    CHECK_FALSE(hiddenRetitle.render.has_value());

    const OverlayActions liveRetitle = LiveController().ApplyMenuEffect(OverlayEffect::RetitleAndRepaint,
        DrivingSnapshot(), settings, viewport, false, 0);
    CHECK(liveRetitle.retitle);
    REQUIRE(liveRetitle.render.has_value());
}

TEST_CASE("a relayout menu effect bypasses the refresh throttle and re-places the overlays") {
    SettingsState settings;
    settings.position = WindowPosition{300, 400, true};
    const GameViewport viewport = ClientViewport();
    OverlayController controller;
    REQUIRE(Placement(controller.Refresh(DrivingSnapshot(), settings, viewport, false, 1000, false)).place);

    const OverlayActions actions =
        controller.ApplyMenuEffect(OverlayEffect::Relayout, DrivingSnapshot(), settings, viewport, false, 1100);
    const OverlayPlacement placed = Placement(actions);
    CHECK(placed.place);
    CHECK(placed.showMain);
    CHECK(placed.mainX == 300);
    CHECK(placed.mainY == 400);
    REQUIRE(actions.render.has_value());
    CHECK_FALSE(actions.retitle);
    CHECK_FALSE(actions.raiseMenu);
}

TEST_CASE("a relayout menu effect on inactive overlays emits placement without a render") {
    SettingsState settings;
    settings.position = WindowPosition{300, 400, true};
    settings.showGMeter = true;
    const GameViewport viewport = ClientViewport();
    OverlayController controller;

    const OverlayActions actions =
        controller.ApplyMenuEffect(OverlayEffect::Relayout, TelemetrySnapshot{}, settings, viewport, false, 1000);
    const OverlayPlacement placed = Placement(actions);
    CHECK_FALSE(placed.showMain);
    CHECK_FALSE(placed.place);
    CHECK_FALSE(actions.render.has_value());
}

TEST_CASE("a relayout and raise menu effect asks the host to raise the settings menu") {
    const SettingsState settings;
    const GameViewport viewport = ClientViewport();
    OverlayController controller;
    REQUIRE(Placement(controller.Refresh(DrivingSnapshot(), settings, viewport, false, 0, false)).place);

    const OverlayActions actions = controller.ApplyMenuEffect(OverlayEffect::RelayoutAndRaise, DrivingSnapshot(),
        settings, viewport, false, 100);
    CHECK(actions.raiseMenu);
    CHECK_FALSE(actions.retitle);
    CHECK(Placement(actions).place);
    CHECK(actions.render.has_value());
}

TEST_CASE("a none menu effect emits no overlay instruction on a live controller") {
    const SettingsState settings;
    OverlayController controller = LiveController();

    const OverlayActions actions = controller.ApplyMenuEffect(OverlayEffect::None, DrivingSnapshot(), settings,
        ClientViewport(), false, 100);
    CHECK_FALSE(actions.render.has_value());
    CHECK_FALSE(actions.placement.has_value());
    CHECK_FALSE(actions.retitle);
    CHECK_FALSE(actions.raiseMenu);
    CHECK_FALSE(actions.movable.has_value());
    CHECK_FALSE(actions.persistPositions);
    CHECK(actions.glowTimer == TimerCommand::Unchanged);
    CHECK(actions.gMeterTimer == TimerCommand::Unchanged);
}

TEST_CASE("overlay controller defaults the overlays relative to the game viewport") {
    const SettingsState settings;
    OverlayController controller;
    const MainPanelRequest panels = BaseMainPanelRequest(TelemetrySnapshot{}, settings);

    const OverlayPlacement refresh = Placement(controller.Refresh(DrivingSnapshot(), settings, ClientViewport(), false, 0, true));

    CHECK(refresh.place);
    CHECK(refresh.main.width == panels.MainSize().width);
    CHECK(refresh.main.height == panels.MainSize().height);
    CHECK(refresh.main.windowWidth == panels.MainSize().windowWidth);
    CHECK(refresh.main.windowHeight == panels.MainSize().windowHeight);
    CHECK(refresh.mainX == 412);
    CHECK(refresh.mainY == 498);
    CHECK(refresh.card.width == panels.CardSize().width);
    CHECK(refresh.cardX == 412 + kGCardLeft);
    CHECK(refresh.cardY == 498 - refresh.main.height - kCardGap);
}

TEST_CASE("overlay controller clamps a saved position that overflows both client axes") {
    SettingsState settings;
    settings.position = WindowPosition{5000, -900, true};
    const GameViewport viewport = ClientViewport();
    OverlayController controller;

    const OverlayPlacement refresh = Placement(controller.Refresh(DrivingSnapshot(), settings, viewport, false, 0, true));

    CHECK(refresh.place);
    CHECK(refresh.mainX == viewport.left + viewport.width - refresh.main.width);
    CHECK(refresh.mainX != settings.position.x);
    CHECK(refresh.mainY == viewport.top);
    CHECK(refresh.mainY != settings.position.y);
    CHECK(refresh.cardX == viewport.left + viewport.width - refresh.card.width);
    CHECK(refresh.cardY == viewport.top);
}

TEST_CASE("overlay controller clamps saved placement inside the game client area") {
    SettingsState settings;
    settings.position = WindowPosition{300, 400, true};
    const GameViewport viewport = ClientViewport();
    OverlayController controller;

    const OverlayPlacement placed = Placement(controller.Refresh(DrivingSnapshot(), settings, viewport, false, 0, true));
    CHECK(placed.mainX == 300);
    CHECK(placed.mainY == 400);

    settings.position = WindowPosition{-500, 5000, true};
    const OverlayPlacement clamped = Placement(controller.Refresh(DrivingSnapshot(), settings, viewport, false, 1000, true));
    CHECK(clamped.mainX == viewport.left);
    CHECK(clamped.mainY == 746);
    CHECK(clamped.cardX == clamped.mainX + kGCardLeft);
    CHECK(clamped.cardY == clamped.mainY - clamped.main.height - kCardGap);

    GameViewport withoutClient = viewport;
    withoutClient.hasClient = false;
    const OverlayPlacement unplaced =
        Placement(controller.Refresh(DrivingSnapshot(), settings, withoutClient, false, 2000, true));
    CHECK(unplaced.showMain);
    CHECK_FALSE(unplaced.place);
    CHECK(unplaced.mainX == -500);
    CHECK(unplaced.mainY == 5000);
}

TEST_CASE("overlay controller clamps the separated g meter card inside the game client area") {
    SettingsState settings;
    settings.gMeterSeparate = true;
    settings.gMeterPosition = WindowPosition{5000, -900, true};
    const GameViewport viewport = ClientViewport();
    OverlayController controller;

    const OverlayPlacement refresh = Placement(controller.Refresh(DrivingSnapshot(), settings, viewport, false, 0, true));
    CHECK(refresh.showCard);
    CHECK(refresh.cardX == viewport.left + viewport.width - refresh.card.width);
    CHECK(refresh.cardY == viewport.top);
}

TEST_CASE("toggling drag mode emits placement, movability and persistence atomically") {
    const SettingsState settings;
    const GameViewport viewport = ClientViewport();
    OverlayController controller;
    CHECK_FALSE(controller.DragMode());

    const OverlayActions entered = controller.ToggleDragMode(DrivingSnapshot(), settings, viewport, false, 0);
    const OverlayPlacement dragging = Placement(entered);
    CHECK(dragging.showMain);
    CHECK_FALSE(dragging.place);
    REQUIRE(entered.movable.has_value());
    CHECK(*entered.movable);
    CHECK(entered.persistPositions);
    CHECK(entered.gMeterTimer == TimerCommand::Start);
    REQUIRE(entered.render.has_value());
    CHECK(entered.render->dragMode);
    CHECK(controller.DragMode());

    controller.StepGMeter(DrivingSnapshot(), settings, 50);

    const OverlayActions left = controller.ToggleDragMode(DrivingSnapshot(), settings, viewport, false, 100);
    const OverlayPlacement placed = Placement(left);
    CHECK(placed.showMain);
    CHECK(placed.place);
    REQUIRE(left.movable.has_value());
    CHECK_FALSE(*left.movable);
    CHECK_FALSE(left.persistPositions);
    CHECK(left.gMeterTimer == TimerCommand::Unchanged);
    REQUIRE(left.render.has_value());
    CHECK_FALSE(left.render->dragMode);
    CHECK_FALSE(controller.DragMode());

    controller.ToggleDragMode(DrivingSnapshot(), settings, viewport, false, 200);
    controller.Shutdown();
    CHECK_FALSE(controller.DragMode());
    CHECK(controller.ToggleDragMode(DrivingSnapshot(), settings, viewport, false, 300).persistPositions);
}

TEST_CASE("shutdown persists positions only while drag mode is active and resets the overlay state") {
    const SettingsState settings;
    const GameViewport viewport = ClientViewport();
    OverlayController controller;
    controller.Refresh(DrivingSnapshot(), settings, viewport, false, 0, true);
    REQUIRE(controller.StepGMeter(AcceleratedSnapshot(Vec2{0.0f, 9.80665f}), settings, 1000).render.has_value());

    const OverlayActions idle = controller.Shutdown();
    CHECK_FALSE(idle.persistPositions);
    CHECK_FALSE(controller.CurrentGForce().available);
    CHECK_FALSE(Placement(controller.Refresh(TelemetrySnapshot{}, settings, viewport, false, 0, true)).showMain);
    CHECK_FALSE(controller.StepGMeter(AcceleratedSnapshot(Vec2{0.0f, 9.80665f}), settings, 1250).render.has_value());

    controller.Refresh(DrivingSnapshot(), settings, viewport, false, 0, true);
    controller.ToggleDragMode(DrivingSnapshot(), settings, viewport, false, 0);
    const OverlayActions persisted = controller.Shutdown();
    CHECK(persisted.persistPositions);
    CHECK_FALSE(controller.DragMode());
    const OverlayActions afterShutdown = controller.Refresh(DrivingSnapshot(), settings, viewport, false, 0, true);
    const OverlayPlacement placed = Placement(afterShutdown);
    CHECK(placed.place);
    CHECK(placed.showMain);
}

TEST_CASE("the g meter advances only while an overlay is live") {
    const SettingsState settings;
    OverlayController hidden;
    CHECK_FALSE(hidden.StepGMeter(AcceleratedSnapshot(Vec2{0.0f, 9.80665f}), settings, 1000).render.has_value());
    CHECK_FALSE(hidden.CurrentGForce().available);

    OverlayController visible = LiveController();
    const OverlayActions shown =
        visible.StepGMeter(AcceleratedSnapshot(Vec2{0.0f, 9.80665f}), settings, 1000);
    REQUIRE(shown.render.has_value());
    CHECK(shown.render->gForce.available);
    CHECK(visible.CurrentGForce().available);

    OverlayController dragging;
    dragging.ToggleDragMode(DrivingSnapshot(), settings, ClientViewport(), false, 0);
    const OverlayActions dragged =
        dragging.StepGMeter(AcceleratedSnapshot(Vec2{0.0f, 9.80665f}), settings, 1000);
    CHECK(dragged.render.has_value());
    CHECK(dragging.CurrentGForce().available);
}

TEST_CASE("the g meter keeps smoothing while hidden without requesting a render") {
    SettingsState settings;
    settings.showGMeter = false;
    OverlayController controller;
    controller.Refresh(DrivingSnapshot(), settings, ClientViewport(), false, 0, true);

    const OverlayActions first =
        controller.StepGMeter(AcceleratedSnapshot(Vec2{0.0f, 9.80665f}), settings, 1000);
    CHECK_FALSE(first.render.has_value());
    const Vec2 applied = controller.CurrentGForce().bodyG;

    const OverlayActions advanced =
        controller.StepGMeter(AcceleratedSnapshot(Vec2{9.80665f, 0.0f}), settings, 1050);
    CHECK_FALSE(advanced.render.has_value());
    const Vec2 smoothed = controller.CurrentGForce().bodyG;
    CHECK(smoothed.z < applied.z);
    CHECK(smoothed.x > applied.x);
}

TEST_CASE("the g meter timer follows the live overlay state") {
    const SettingsState settings;
    const GameViewport viewport = ClientViewport();
    OverlayController controller;

    CHECK(controller.Refresh(TelemetrySnapshot{}, settings, viewport, false, 0, true).gMeterTimer ==
        TimerCommand::Unchanged);
    CHECK(controller.Refresh(DrivingSnapshot(), settings, viewport, false, 250, true).gMeterTimer ==
        TimerCommand::Start);
    controller.StepGMeter(DrivingSnapshot(), settings, 300);
    CHECK(controller.Refresh(DrivingSnapshot(), settings, viewport, false, 500, true).gMeterTimer ==
        TimerCommand::Unchanged);
    CHECK(controller.Refresh(TelemetrySnapshot{}, settings, viewport, false, 750, true).gMeterTimer ==
        TimerCommand::Stop);

    OverlayController dragging;
    CHECK(dragging.ToggleDragMode(TelemetrySnapshot{}, settings, viewport, false, 0).gMeterTimer ==
        TimerCommand::Start);
    dragging.StepGMeter(TelemetrySnapshot{}, settings, 50);
    CHECK(dragging.ToggleDragMode(TelemetrySnapshot{}, settings, viewport, false, 100).gMeterTimer ==
        TimerCommand::Stop);
    CHECK(dragging.ToggleDragMode(TelemetrySnapshot{}, settings, viewport, false, 200).gMeterTimer ==
        TimerCommand::Start);

    OverlayController visible;
    CHECK(visible.Refresh(DrivingSnapshot(), settings, viewport, false, 0, true).gMeterTimer == TimerCommand::Start);
    visible.StepGMeter(DrivingSnapshot(), settings, 50);
    CHECK(visible.ToggleDragMode(DrivingSnapshot(), settings, viewport, false, 100).gMeterTimer ==
        TimerCommand::Unchanged);
    CHECK(visible.ToggleDragMode(DrivingSnapshot(), settings, viewport, false, 200).gMeterTimer ==
        TimerCommand::Unchanged);

    CHECK(visible.Shutdown().gMeterTimer == TimerCommand::Stop);
    CHECK(visible.Refresh(DrivingSnapshot(), settings, viewport, false, 1000, true).gMeterTimer == TimerCommand::Start);
    CHECK(visible.Shutdown().gMeterTimer == TimerCommand::Stop);
    CHECK(visible.Refresh(TelemetrySnapshot{}, settings, viewport, false, 2000, true).gMeterTimer ==
        TimerCommand::Unchanged);
}

TEST_CASE("a timer start is repeated until its animation or meter advances") {
    const SettingsState settings;
    const GameViewport viewport = ClientViewport();

    OverlayController meter;
    REQUIRE(meter.Refresh(DrivingSnapshot(), settings, viewport, false, 0, true).gMeterTimer == TimerCommand::Start);
    CHECK(meter.Refresh(DrivingSnapshot(), settings, viewport, false, 250, true).gMeterTimer == TimerCommand::Start);
    meter.StepGMeter(DrivingSnapshot(), settings, 300);
    CHECK(meter.Refresh(DrivingSnapshot(), settings, viewport, false, 500, true).gMeterTimer == TimerCommand::Unchanged);

    OverlayController glow;
    REQUIRE(glow.WakeGlow(LowBeamSnapshot(), 0).glowTimer == TimerCommand::Start);
    CHECK(glow.WakeGlow(LowBeamSnapshot(), 16).glowTimer == TimerCommand::Start);
    glow.StepGlow(LowBeamSnapshot(), settings, 32);
    CHECK(glow.WakeGlow(LowBeamSnapshot(), 32).glowTimer == TimerCommand::Unchanged);
}

TEST_CASE("the g meter reading converges on the applied acceleration") {
    const SettingsState settings;
    OverlayController controller = LiveController();
    CHECK_FALSE(controller.CurrentGForce().available);

    REQUIRE(controller.StepGMeter(AcceleratedSnapshot(Vec2{0.0f, 9.80665f}), settings, 1000).render.has_value());
    const GForceReading applied = controller.CurrentGForce();
    REQUIRE(applied.available);
    CHECK(applied.bodyG.z == doctest::Approx(1.0f));
    CHECK(applied.magnitude == doctest::Approx(1.0));

    long long now = 1000;
    double previous = applied.magnitude;
    for (int step = 0; step < 8; ++step) {
        now += 50;
        controller.StepGMeter(AcceleratedSnapshot(Vec2{0.0f, 4.903325f}), settings, now);
        const double magnitude = controller.CurrentGForce().magnitude;
        CHECK(magnitude < previous);
        CHECK(magnitude > 0.5);
        previous = magnitude;
    }
    CHECK(previous < 0.55);
}

TEST_CASE("the g meter holds its peak and then decays it across the wall clock") {
    const SettingsState settings;
    OverlayController controller = LiveController();
    long long now = 1000;
    REQUIRE(controller.StepGMeter(AcceleratedSnapshot(Vec2{0.0f, 9.80665f}), settings, now).render.has_value());
    REQUIRE(controller.CurrentGForce().peak == doctest::Approx(1.0));

    now += 600;
    controller.StepGMeter(AcceleratedSnapshot(Vec2{0.0f, 0.0f}), settings, now);
    CHECK(controller.CurrentGForce().peak == doctest::Approx(1.0));
    CHECK(controller.CurrentGForce().magnitude < 1.0);

    now += 4500;
    controller.StepGMeter(AcceleratedSnapshot(Vec2{0.0f, 0.0f}), settings, now);
    const GForceReading afterHold = controller.CurrentGForce();
    CHECK(afterHold.peak < 1.0);
    CHECK(afterHold.peak > afterHold.magnitude);

    now += 500;
    controller.StepGMeter(AcceleratedSnapshot(Vec2{0.0f, 0.0f}), settings, now);
    const GForceReading decaying = controller.CurrentGForce();
    CHECK(decaying.peak < afterHold.peak);
    CHECK(decaying.peak >= decaying.magnitude);
}

TEST_CASE("the g meter trail retains the most recent samples and drops the oldest") {
    const SettingsState settings;
    OverlayController controller = LiveController();
    constexpr int kExtraSamples = 20;
    constexpr float kSampleG = 9.80665f;
    constexpr int captures = kGTrailLength + kExtraSamples;
    for (int sample = 1; sample <= captures; ++sample) {
        CAPTURE(sample);
        REQUIRE(controller.StepGMeter(AcceleratedSnapshot(Vec2{sample * kSampleG, 0.0f}), settings, 1000)
            .render.has_value());
    }

    const GForceReading reading = controller.CurrentGForce();
    REQUIRE(reading.trail.size() == static_cast<size_t>(kGTrailLength));
    CHECK(reading.trail.back().x == doctest::Approx(static_cast<float>(captures)));
    constexpr int oldestRetained = captures - kGTrailLength + 1;
    CHECK(reading.trail.front().x == doctest::Approx(static_cast<float>(oldestRetained)));
    for (size_t index = 1; index < reading.trail.size(); ++index) {
        CAPTURE(index);
        CHECK(reading.trail[index].x > reading.trail[index - 1].x);
    }
}

TEST_CASE("the g meter pipeline damps cruise jitter and still follows a hard brake") {
    const SettingsState settings;
    FakeScsApi fake;
    Telemetry telemetry;
    REQUIRE(RegisterTelemetry(fake, telemetry));
    OverlayController controller = LiveController();

    constexpr scs_timestamp_t kGameFrameMicros = 3000;
    constexpr long long kMeterStepMs = 33;
    constexpr int kCruiseSteps = 120;
    constexpr int kObservedSteps = 40;
    constexpr double kCruiseSpeed = 22.0;
    constexpr double kCruiseDeceleration = 0.2 * kGravity;
    constexpr double kBrakeDeceleration = 0.9 * kGravity;
    constexpr double kJitterHz = 5.0;
    constexpr double kJitterVelocity = 0.015;
    constexpr int kBrakeEarlySteps = 4;
    constexpr int kBrakeSettleSteps = 16;
    constexpr double kFrameSeconds = static_cast<double>(kGameFrameMicros) / 1000000.0;
    constexpr double kMeterStepSeconds = static_cast<double>(kMeterStepMs) / 1000.0;
    constexpr int kGameFramesPerMeterStep = static_cast<int>(kMeterStepSeconds / kFrameSeconds);
    constexpr double kCruiseG = kCruiseDeceleration / kGravity;
    constexpr double kBrakeG = kBrakeDeceleration / kGravity;
    constexpr size_t kMinimumTrailSamples = static_cast<size_t>(1.0 / kMeterStepSeconds);
    const double turnsToRadians = 2.0 * std::acos(-1.0);
    const double jitterAngularRate = turnsToRadians * kJitterHz;
    const double commandedRipple = jitterAngularRate * kJitterVelocity / kGravity;
    const double dampingCeiling = 0.6 * commandedRipple;

    scs_timestamp_t physics = 1000000;
    long long now = 1000;
    double simSeconds = 0.0;
    double speed = kCruiseSpeed;
    auto driveMeterStep = [&](double deceleration) {
        for (int frame = 0; frame < kGameFramesPerMeterStep; ++frame) {
            physics += kGameFrameMicros;
            simSeconds += kFrameSeconds;
            speed -= deceleration * kFrameSeconds;
            const double velocity = speed + kJitterVelocity * std::sin(jitterAngularRate * simSeconds);
            DriveFrame(fake, MotionStep{}.At(physics).Moving(0.0f, 0.0f, static_cast<float>(-velocity)));
        }
        now += kMeterStepMs;
        controller.StepGMeter(telemetry.Read(), settings, now);
    };

    double widest = 0.0;
    double total = 0.0;
    for (int step = 0; step < kCruiseSteps + kObservedSteps; ++step) {
        driveMeterStep(kCruiseDeceleration);
        if (step < kCruiseSteps) continue;
        const double shown = controller.CurrentGForce().magnitude;
        widest = std::max(widest, std::abs(shown - kCruiseG));
        total += shown;
    }
    CAPTURE(widest);
    CAPTURE(dampingCeiling);
    CHECK(widest < dampingCeiling);
    CHECK(total / static_cast<double>(kObservedSteps) == doctest::Approx(kCruiseG).epsilon(0.05));

    for (int step = 0; step < kBrakeSettleSteps; ++step) {
        driveMeterStep(kBrakeDeceleration);
        if (step + 1 == kBrakeEarlySteps) {
            const double early = controller.CurrentGForce().magnitude;
            CAPTURE(early);
            CHECK(early > kCruiseG + 0.5 * (kBrakeG - kCruiseG));
        }
    }
    const double settled = controller.CurrentGForce().magnitude;
    CAPTURE(settled);
    CAPTURE(kBrakeG);
    CHECK(settled > kCruiseG + 0.75 * (kBrakeG - kCruiseG));
    CHECK(settled < kBrakeG + 0.15 * (kBrakeG - kCruiseG));
    CHECK(controller.CurrentGForce().trail.size() >= kMinimumTrailSamples);
}

TEST_CASE("the g meter clears its reading when acceleration is absent") {
    const SettingsState settings;
    OverlayController controller = LiveController();
    REQUIRE(controller.StepGMeter(AcceleratedSnapshot(Vec2{9.80665f, 0.0f}), settings, 1000).render.has_value());
    REQUIRE(controller.CurrentGForce().available);
    REQUIRE_FALSE(controller.CurrentGForce().trail.empty());

    controller.StepGMeter(AcceleratedSnapshot(std::nullopt), settings, 1050);

    const GForceReading cleared = controller.CurrentGForce();
    CHECK_FALSE(cleared.available);
    CHECK(cleared.trail.empty());
    CHECK(cleared.magnitude == doctest::Approx(0.0));
    CHECK(cleared.peak == doctest::Approx(0.0));
}

TEST_CASE("the g meter damps a steady oscillation around a cruising reading") {
    const SettingsState settings;
    OverlayController controller = LiveController();
    constexpr double kCentre = 0.4;
    constexpr double kRipple = 0.08;
    constexpr double kRippleHz = 4.0;
    constexpr int kSettleSteps = 60;
    constexpr int kObservedSteps = 30;
    constexpr long long kStepMs = 33;

    long long now = 1000;
    double widest = 0.0;
    double total = 0.0;
    for (int step = 0; step < kSettleSteps + kObservedSteps; ++step) {
        now += kStepMs;
        const double seconds = (static_cast<double>(step) + 1.0) * static_cast<double>(kStepMs) / 1000.0;
        const double raw = kCentre + kRipple * std::sin(2.0 * std::acos(-1.0) * kRippleHz * seconds);
        controller.StepGMeter(AcceleratedSnapshot(Vec2{0.0f, static_cast<float>(raw * kGravity)}), settings, now);
        if (step < kSettleSteps) continue;
        const double shown = controller.CurrentGForce().magnitude;
        widest = std::max(widest, std::abs(shown - kCentre));
        total += shown;
    }
    CHECK(widest < kRipple * 0.5);
    CHECK(total / static_cast<double>(kObservedSteps) == doctest::Approx(kCentre).epsilon(0.05));
}

TEST_CASE("the g meter adapts faster to a large step than to a slow drift") {
    const SettingsState settings;
    constexpr long long kStepMs = 33;
    constexpr int kSteps = 6;

    OverlayController abrupt = LiveController();
    OverlayController drifting = LiveController();
    long long now = 1000;
    double drift = 0.0;
    for (int step = 0; step < kSteps; ++step) {
        now += kStepMs;
        abrupt.StepGMeter(AcceleratedSnapshot(Vec2{0.0f, static_cast<float>(kGravity)}), settings, now);
        drift += 0.02;
        drifting.StepGMeter(AcceleratedSnapshot(Vec2{0.0f, static_cast<float>(drift * kGravity)}), settings, now);
    }
    const double abruptProgress = abrupt.CurrentGForce().magnitude / 1.0;
    const double driftProgress = drifting.CurrentGForce().magnitude / drift;
    CHECK(abruptProgress > 0.9);
    CHECK(driftProgress < 0.75);
    CHECK(abruptProgress > driftProgress + 0.2);
}

TEST_CASE("a diagonal g load converges on the commanded vector magnitude") {
    const SettingsState settings;
    constexpr long long kStepMs = 33;
    constexpr int kSettleSteps = 20;
    constexpr double kLoad = 0.8;
    const double component = kLoad / std::sqrt(2.0);

    OverlayController diagonal = LiveController();
    long long now = 1000;
    GForceReading across;
    for (int step = 0; step < kSettleSteps; ++step) {
        now += kStepMs;
        diagonal.StepGMeter(
            AcceleratedSnapshot(Vec2{static_cast<float>(component * kGravity), static_cast<float>(component * kGravity)}), settings, now);
        CAPTURE(step);
        across = diagonal.CurrentGForce();
        CHECK(across.bodyG.x == doctest::Approx(across.bodyG.z).epsilon(0.0001));
        CHECK(across.magnitude <= kLoad + 0.01);
    }
    CHECK(across.magnitude == doctest::Approx(kLoad).epsilon(0.02));
    CHECK(across.bodyG.x == doctest::Approx(component).epsilon(0.02));
}

TEST_CASE("the g meter passes readings straight through when no wall clock elapses") {
    const SettingsState settings;
    OverlayController controller = LiveController();
    controller.StepGMeter(AcceleratedSnapshot(Vec2{0.0f, static_cast<float>(0.25 * kGravity)}), settings, 1000);

    controller.StepGMeter(AcceleratedSnapshot(Vec2{static_cast<float>(0.9 * kGravity), static_cast<float>(-0.6 * kGravity)}), settings, 1000);

    const GForceReading reading = controller.CurrentGForce();
    CHECK(reading.bodyG.x == doctest::Approx(0.9f));
    CHECK(reading.bodyG.z == doctest::Approx(-0.6f));
}

TEST_CASE("the g meter clamps a long wall clock step to half a second") {
    const SettingsState settings;
    OverlayController capped = LiveController();
    OverlayController stretched = LiveController();
    capped.StepGMeter(AcceleratedSnapshot(Vec2{0.0f, static_cast<float>(0.1 * kGravity)}), settings, 1000);
    stretched.StepGMeter(AcceleratedSnapshot(Vec2{0.0f, static_cast<float>(0.1 * kGravity)}), settings, 1000);

    capped.StepGMeter(AcceleratedSnapshot(Vec2{0.0f, static_cast<float>(0.9 * kGravity)}), settings, 1500);
    stretched.StepGMeter(AcceleratedSnapshot(Vec2{0.0f, static_cast<float>(0.9 * kGravity)}), settings, 6000);

    const GForceReading halfSecond = capped.CurrentGForce();
    const GForceReading fiveSeconds = stretched.CurrentGForce();
    CHECK(fiveSeconds.bodyG.z == doctest::Approx(halfSecond.bodyG.z).epsilon(0.0001));
    CHECK(halfSecond.bodyG.z < 0.9f);
    CHECK(halfSecond.bodyG.z > 0.1f);
}

TEST_CASE("the g meter initializes directly on the first reading after a gap") {
    const SettingsState settings;
    OverlayController controller = LiveController();
    REQUIRE(controller.StepGMeter(AcceleratedSnapshot(Vec2{0.0f, static_cast<float>(kGravity)}), settings, 1000)
        .render.has_value());
    controller.StepGMeter(AcceleratedSnapshot(Vec2{0.0f, static_cast<float>(kGravity)}), settings, 1030);
    controller.StepGMeter(AcceleratedSnapshot(std::nullopt), settings, 1060);

    controller.StepGMeter(
        AcceleratedSnapshot(Vec2{static_cast<float>(0.6 * kGravity), static_cast<float>(-0.35 * kGravity)}),
        settings, 1090);

    const GForceReading restarted = controller.CurrentGForce();
    REQUIRE(restarted.available);
    CHECK(restarted.bodyG.x == doctest::Approx(0.6f).epsilon(0.0001));
    CHECK(restarted.bodyG.z == doctest::Approx(-0.35f).epsilon(0.0001));
    CHECK(restarted.trail.size() == 1);
}

TEST_CASE("the glow timer starts when the target light state differs and stops once settled") {
    const SettingsState settings;
    const GameViewport viewport = ClientViewport();
    OverlayController controller;

    CHECK(controller.Refresh(TelemetrySnapshot{}, settings, viewport, false, 0, true).glowTimer == TimerCommand::Unchanged);
    CHECK(controller.Refresh(LowBeamSnapshot(), settings, viewport, false, 1000, true).glowTimer == TimerCommand::Start);
    CHECK(controller.StepGlow(LowBeamSnapshot(), settings, 1016).glowTimer == TimerCommand::Unchanged);
    CHECK(controller.Refresh(LowBeamSnapshot(), settings, viewport, false, 1016, true).glowTimer == TimerCommand::Unchanged);
    CHECK(controller.WakeGlow(LowBeamSnapshot(), 1016).glowTimer == TimerCommand::Unchanged);

    long long settled = 1016;
    SettleGlow(controller, LowBeamSnapshot(), settings, settled);
    CHECK(controller.Refresh(LowBeamSnapshot(), settings, viewport, false, settled, true).glowTimer == TimerCommand::Unchanged);
    CHECK(controller.Refresh(HighBeamSnapshot(), settings, viewport, false, settled, true).glowTimer == TimerCommand::Start);
}

TEST_CASE("waking the glow starts the timer only while it is idle and the target differs") {
    const SettingsState settings;
    OverlayController controller = LiveController();

    CHECK(controller.WakeGlow(TelemetrySnapshot{}, 0).glowTimer == TimerCommand::Unchanged);
    CHECK(controller.WakeGlow(HighBeamSnapshot(), 0).glowTimer == TimerCommand::Start);
    REQUIRE(RenderedGlow(controller.StepGlow(HighBeamSnapshot(), settings, 16)).blue > 0.0);
    CHECK(controller.WakeGlow(HighBeamSnapshot(), 16).glowTimer == TimerCommand::Unchanged);

    long long settled = 0;
    SettleGlow(controller, HighBeamSnapshot(), settings, settled);
    CHECK(controller.WakeGlow(HighBeamSnapshot(), settled).glowTimer == TimerCommand::Unchanged);
    CHECK(controller.WakeGlow(LowBeamSnapshot(), settled).glowTimer == TimerCommand::Start);
}

TEST_CASE("the panel glow lights only the strongest lamp") {
    const SettingsState settings;
    OverlayController controller = LiveController();

    TelemetrySnapshot parking;
    parking.parkingLights = true;
    REQUIRE(controller.WakeGlow(parking, 0).glowTimer == TimerCommand::Start);
    long long now = 0;
    const GlowLevels parkingLevels = SettleGlow(controller, parking, settings, now);
    CHECK(parkingLevels.Active());
    CHECK(parkingLevels.white > 0.0);
    CHECK(parkingLevels.white < 1.0);
    CHECK(parkingLevels.blue == doctest::Approx(0.0));

    TelemetrySnapshot lowBeam = parking;
    lowBeam.lowBeam = true;
    REQUIRE(controller.WakeGlow(lowBeam, now).glowTimer == TimerCommand::Start);
    const GlowLevels lowBeamLevels = SettleGlow(controller, lowBeam, settings, now);
    CHECK(lowBeamLevels.white > parkingLevels.white);
    CHECK(lowBeamLevels.blue == doctest::Approx(0.0));

    TelemetrySnapshot highBeam = lowBeam;
    highBeam.highBeam = true;
    REQUIRE(controller.WakeGlow(highBeam, now).glowTimer == TimerCommand::Start);
    const GlowLevels highBeamLevels = SettleGlow(controller, highBeam, settings, now);
    CHECK(highBeamLevels.Active());
    CHECK(highBeamLevels.white == doctest::Approx(0.0));
    CHECK(highBeamLevels.blue > 0.0);
}

TEST_CASE("the panel glow follows each blinker edge independently") {
    const SettingsState settings;
    OverlayController controller = LiveController();

    TelemetrySnapshot left;
    left.leftBlinker = true;
    REQUIRE(controller.WakeGlow(left, 0).glowTimer == TimerCommand::Start);
    long long leftSettled = 0;
    const GlowLevels leftLevels = SettleGlow(controller, left, settings, leftSettled);
    CHECK(leftLevels.left == doctest::Approx(1.0));
    CHECK(leftLevels.right == doctest::Approx(0.0));

    TelemetrySnapshot right;
    right.rightBlinker = true;
    long long rightSettled = leftSettled + 16;
    REQUIRE(controller.WakeGlow(right, leftSettled).glowTimer == TimerCommand::Start);
    const GlowLevels switching = RenderedGlow(controller.StepGlow(right, settings, rightSettled));
    CHECK(switching.left > 0.0);
    CHECK(switching.left < 1.0);
    CHECK(switching.right > 0.0);
    CHECK(switching.right < 1.0);

    const GlowLevels rightLevels = SettleGlow(controller, right, settings, rightSettled);
    CHECK(rightSettled > leftSettled);
    CHECK(rightLevels.right == doctest::Approx(1.0));
    CHECK(rightLevels.left == doctest::Approx(0.0));
}

TEST_CASE("the panel glow advances at most one frame per step") {
    const SettingsState settings;
    OverlayController settled = LiveController();
    REQUIRE(settled.WakeGlow(LowBeamSnapshot(), 0).glowTimer == TimerCommand::Start);
    long long settledAt = 0;
    const GlowLevels targetLevels = SettleGlow(settled, LowBeamSnapshot(), settings, settledAt);
    REQUIRE(targetLevels.white > 0.0);

    OverlayController controller = LiveController();
    REQUIRE(controller.WakeGlow(LowBeamSnapshot(), 0).glowTimer == TimerCommand::Start);
    const OverlayActions jumped = controller.StepGlow(LowBeamSnapshot(), settings, 5000);
    CHECK(jumped.glowTimer == TimerCommand::Unchanged);
    const double partial = RenderedGlow(jumped).white;
    CHECK(partial > 0.0);
    CHECK(partial < targetLevels.white);

    CHECK(RenderedGlow(controller.StepGlow(LowBeamSnapshot(), settings, 3000)).white == doctest::Approx(partial));
}

TEST_CASE("glow steps render only while the overlays are live and report the stop when settled") {
    const SettingsState settings;
    OverlayController controller;
    REQUIRE(controller.WakeGlow(LowBeamSnapshot(), 0).glowTimer == TimerCommand::Start);

    bool stopped = false;
    for (long long step = 0; step < 200 && !stopped; ++step) {
        const OverlayActions actions = controller.StepGlow(LowBeamSnapshot(), settings, (step + 1) * 16);
        CAPTURE(step);
        CHECK_FALSE(actions.render.has_value());
        stopped = actions.glowTimer == TimerCommand::Stop;
    }
    CHECK(stopped);
}

TEST_CASE("overlay controller shutdown clears drag mode, the g meter and the glow") {
    const SettingsState settings;
    OverlayController controller;
    controller.ToggleDragMode(DrivingSnapshot(), settings, ClientViewport(), false, 0);
    controller.Refresh(DrivingSnapshot(), settings, ClientViewport(), false, 0, true);
    REQUIRE(controller.StepGMeter(AcceleratedSnapshot(Vec2{0.0f, 9.80665f}), settings, 1000).render.has_value());
    REQUIRE(controller.WakeGlow(LowBeamSnapshot(), 1000).glowTimer == TimerCommand::Start);
    REQUIRE(controller.StepGlow(LowBeamSnapshot(), settings, 1016).glowTimer == TimerCommand::Unchanged);

    controller.Shutdown();

    CHECK_FALSE(controller.DragMode());
    CHECK_FALSE(controller.CurrentGForce().available);
    CHECK_FALSE(controller.StepGMeter(AcceleratedSnapshot(Vec2{0.0f, 9.80665f}), settings, 2000).render.has_value());
    const OverlayActions afterReset = controller.StepGlow(LowBeamSnapshot(), settings, 2000);
    CHECK_FALSE(afterReset.render.has_value());
    CHECK(afterReset.glowTimer == TimerCommand::Unchanged);
    CHECK(controller.Refresh(LowBeamSnapshot(), settings, ClientViewport(), false, 0, true).glowTimer == TimerCommand::Start);
}

TEST_CASE("shutdown stops the glow timer only while the glow is advancing") {
    const SettingsState settings;
    OverlayController advancing = LiveController();
    REQUIRE(advancing.WakeGlow(LowBeamSnapshot(), 0).glowTimer == TimerCommand::Start);
    REQUIRE(advancing.StepGlow(LowBeamSnapshot(), settings, 16).glowTimer == TimerCommand::Unchanged);
    CHECK(advancing.Shutdown().glowTimer == TimerCommand::Stop);

    OverlayController settled = LiveController();
    REQUIRE(settled.WakeGlow(LowBeamSnapshot(), 0).glowTimer == TimerCommand::Start);
    long long now = 0;
    SettleGlow(settled, LowBeamSnapshot(), settings, now);
    CHECK(settled.Shutdown().glowTimer == TimerCommand::Unchanged);
}

TEST_CASE("overlay controller builds the main panel request from its own state") {
    SettingsState settings;
    settings.lightTheme = true;
    settings.gMeterSeparate = true;
    settings.useMph = true;
    settings.accelerationUnit = AccelerationUnit::MetersPerSecondSquared;
    settings.gMeterDisplayMode = GMeterDisplayMode::Detailed;
    settings.language = 2;
    OverlayController controller;
    controller.ToggleDragMode(DrivingSnapshot(), settings, ClientViewport(), false, 0);
    controller.Refresh(DrivingSnapshot(), settings, ClientViewport(), false, 0, true);
    REQUIRE(controller.StepGMeter(AcceleratedSnapshot(Vec2{0.0f, 4.903325f}), settings, 1000).render.has_value());

    TelemetrySnapshot snapshot = DrivingSnapshot();
    snapshot.speedLimitMps = 30.0f;
    snapshot.effectiveThrottle = 0.62f;
    snapshot.effectiveBrake = 0.18f;
    const OverlayActions repaint =
        controller.ApplyMenuEffect(OverlayEffect::Repaint, snapshot, settings, ClientViewport(), false, 1100);
    REQUIRE(repaint.render.has_value());
    const MainPanelRequest& request = *repaint.render;

    CHECK(request.dragMode);
    CHECK(request.speedLimitMps == std::optional<float>{30.0f});
    CHECK(request.gForce.available);
    CHECK(request.gForce.bodyG.z == doctest::Approx(0.5f));
    CHECK(request.pedals.throttle == std::optional<float>{0.62f});
    CHECK(request.pedals.brake == std::optional<float>{0.18f});
}

TEST_CASE("overlay controller propagates pedal inputs independently of g force availability") {
    const SettingsState settings;
    OverlayController controller = LiveController();
    TelemetrySnapshot snapshot = DrivingSnapshot();
    snapshot.effectiveThrottle = 0.4f;
    snapshot.effectiveBrake = std::nullopt;

    const OverlayActions repaint =
        controller.ApplyMenuEffect(OverlayEffect::Repaint, snapshot, settings, ClientViewport(), false, 0);
    REQUIRE(repaint.render.has_value());
    const MainPanelRequest& request = *repaint.render;
    CHECK_FALSE(request.gForce.available);
    CHECK(request.pedals.throttle == std::optional<float>{0.4f});
    CHECK_FALSE(request.pedals.brake.has_value());
}

TEST_CASE("the base main panel request carries the overlay settings and live snapshot values") {
    SettingsState settings;
    settings.lightTheme = true;
    settings.gMeterSeparate = true;
    settings.showGMeter = false;
    settings.useMph = true;
    settings.accelerationUnit = AccelerationUnit::MetersPerSecondSquared;
    settings.gMeterDisplayMode = GMeterDisplayMode::Detailed;
    settings.language = kLanguageCount + 3;

    TelemetrySnapshot snapshot;
    snapshot.speedLimitMps = 25.0f;
    snapshot.effectiveThrottle = 0.35f;
    snapshot.effectiveBrake = 0.15f;
    const MainPanelRequest request = BaseMainPanelRequest(snapshot, settings);

    CHECK(request.lightTheme);
    CHECK(request.gMeterSeparate);
    CHECK_FALSE(request.showGMeter);
    CHECK(request.useMph);
    CHECK(request.accelerationUnit == AccelerationUnit::MetersPerSecondSquared);
    CHECK(request.gMeterDisplayMode == GMeterDisplayMode::Detailed);
    CHECK(request.language == kLanguageCount - 1);
    CHECK_FALSE(request.dragMode);
    CHECK_FALSE(request.gForce.available);
    CHECK(request.speedLimitMps == std::optional<float>{25.0f});
    CHECK_FALSE(request.glow.Active());
    CHECK(request.pedals.throttle == std::optional<float>{0.35f});
    CHECK(request.pedals.brake == std::optional<float>{0.15f});
}

TEST_CASE("detailed mode renders dual independent pedal cursors on the LON bar") {
    MainPanelCompositor compositor{PanelTextures{}};
    for (const bool light : {false, true}) {
        MainPanelRequest probe;
        probe.lightTheme = light;
        probe.gMeterDisplayMode = GMeterDisplayMode::Detailed;
        probe.gForce.available = true;
        const PanelFrames unfilled = compositor.Render(probe);
        const PanelRegion column = GMeterColumn(unfilled.main);
        const PixelSnapshot unfilledPixels(unfilled.main);
        probe.gForce.bodyG = Vec2{0.0f, -0.5f};
        const PanelFrames filled = compositor.Render(probe);
        const std::vector<RowBand> bands = FilledBands(unfilledPixels, filled.main, BarSearch(filled.main));
        REQUIRE(bands.size() == 1);
        const RowBand longitudinalBand = bands.front();
        const PanelRegion longitudinalRows{column.left, longitudinalBand.top, column.right,
            longitudinalBand.bottom};

        MainPanelRequest request;
        request.lightTheme = light;
        request.gMeterDisplayMode = GMeterDisplayMode::Detailed;
        const PanelFrames quiet = compositor.Render(request);
        CHECK(InkBounds(quiet.main, longitudinalRows, IsBrakeInk).Empty());
        CHECK(InkBounds(quiet.main, longitudinalRows, IsThrottleInk).Empty());

        request.pedals = PedalInput{0.005f, 0.004f};
        const PanelFrames deadzone = compositor.Render(request);
        CHECK(InkBounds(deadzone.main, longitudinalRows, IsBrakeInk).Empty());
        CHECK(InkBounds(deadzone.main, longitudinalRows, IsThrottleInk).Empty());

        request.pedals = PedalInput{0.0f, 0.7f};
        const PanelFrames brakeOnly = compositor.Render(request);
        const PixelBounds brakeOnlyBrake = InkBounds(brakeOnly.main, longitudinalRows, IsBrakeInk);
        const PixelBounds brakeOnlyThrottle = InkBounds(brakeOnly.main, longitudinalRows, IsThrottleInk);

        request.pedals = PedalInput{0.8f, 0.0f};
        const PanelFrames throttleOnly = compositor.Render(request);
        const PixelBounds throttleOnlyBrake = InkBounds(throttleOnly.main, longitudinalRows, IsBrakeInk);
        const PixelBounds throttleOnlyThrottle = InkBounds(throttleOnly.main, longitudinalRows, IsThrottleInk);

        request.pedals = PedalInput{0.8f, 0.9f};
        const PanelFrames both = compositor.Render(request);
        const PixelBounds bothBrake = InkBounds(both.main, longitudinalRows, IsBrakeInk);
        const PixelBounds bothThrottle = InkBounds(both.main, longitudinalRows, IsThrottleInk);

        request.pedals = PedalInput{0.2f, 0.0f};
        const PixelBounds gentleThrottle =
            InkBounds(compositor.Render(request).main, longitudinalRows, IsThrottleInk);

        REQUIRE_FALSE(brakeOnlyBrake.Empty());
        CHECK(brakeOnlyThrottle.Empty());
        REQUIRE_FALSE(throttleOnlyThrottle.Empty());
        CHECK(throttleOnlyBrake.Empty());
        REQUIRE_FALSE(bothBrake.Empty());
        REQUIRE_FALSE(bothThrottle.Empty());
        CHECK(bothBrake.left < bothThrottle.left);
        CHECK(bothBrake.right < brakeOnlyBrake.left);
        CHECK(gentleThrottle.right < throttleOnlyThrottle.left);
        CHECK(throttleOnlyThrottle.left == bothThrottle.left);
        CHECK(throttleOnlyThrottle.right == bothThrottle.right);
    }

    MainPanelCompositor cardCompositor{PanelTextures{}};
    MainPanelRequest cardRequest;
    cardRequest.lightTheme = true;
    cardRequest.gMeterDisplayMode = GMeterDisplayMode::Detailed;
    cardRequest.gMeterSeparate = true;
    cardRequest.gForce.available = true;
    const PanelFrames cardUnfilled = cardCompositor.Render(cardRequest);
    const PixelSnapshot cardUnfilledPixels(cardUnfilled.gCard);
    cardRequest.gForce.bodyG = Vec2{0.0f, -0.5f};
    const PanelFrames cardFilled = cardCompositor.Render(cardRequest);
    const std::vector<RowBand> cardBands =
        FilledBands(cardUnfilledPixels, cardFilled.gCard, BarSearch(cardFilled.gCard));
    REQUIRE(cardBands.size() == 1);
    const PanelRegion cardColumn = GMeterColumn(cardFilled.gCard);
    const PanelRegion cardRows{cardColumn.left, cardBands.front().top, cardColumn.right,
        cardBands.front().bottom};

    cardRequest.gForce.available = false;
    cardRequest.gForce.bodyG = Vec2{0.0f, 0.0f};
    const PanelFrames quietCard = cardCompositor.Render(cardRequest);
    REQUIRE(quietCard.gCard.Updated());
    cardRequest.pedals = PedalInput{0.5f, 0.5f};
    const PanelFrames cursoredCard = cardCompositor.Render(cardRequest);
    CHECK_FALSE(cursoredCard.main.Updated());
    CHECK(cursoredCard.gCard.Updated());
    const PixelBounds cardBrake = InkBounds(cursoredCard.gCard, cardRows, IsBrakeInk);
    const PixelBounds cardThrottle = InkBounds(cursoredCard.gCard, cardRows, IsThrottleInk);
    REQUIRE_FALSE(cardBrake.Empty());
    REQUIRE_FALSE(cardThrottle.Empty());
    CHECK(cardBrake.right < cardThrottle.left);

    for (const GMeterDisplayMode mode : {GMeterDisplayMode::Classic, GMeterDisplayMode::Compact}) {
        MainPanelCompositor modeCompositor{PanelTextures{}};
        MainPanelRequest modeRequest;
        modeRequest.gMeterDisplayMode = mode;
        const PanelFrames first = modeCompositor.Render(modeRequest);
        REQUIRE(first.main.Updated());
        modeRequest.pedals = PedalInput{0.8f, 0.4f};
        const PanelFrames second = modeCompositor.Render(modeRequest);
        CHECK_FALSE(second.main.Updated());
    }
}
