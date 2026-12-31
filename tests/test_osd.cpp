#include "osd.h"
#include "test.h"

using namespace ep;

TEST(osd_shows_and_hides_after_duration) {
    OsdClear();
    VolumeOsd o;
    CHECK_EQ(OsdGetVolume(1000, 2000, o), 0.0f);
    OsdShowVolume("SPOTIFY", 45, 1, false, 1000);
    CHECK_EQ(OsdGetVolume(1000, 2000, o), 1.0f);
    CHECK_EQ(o.level, 45);
    CHECK_EQ(o.label, std::string("SPOTIFY"));
    CHECK_EQ(OsdGetVolume(2500, 2000, o), 1.0f);
    const float fading = OsdGetVolume(2900, 2000, o);  // last 300 ms fade out
    CHECK(fading > 0.0f && fading < 1.0f);
    CHECK_EQ(OsdGetVolume(3000, 2000, o), 0.0f);  // gone after exactly 2 s
    CHECK_EQ(OsdGetVolume(3001, 2000, o), 0.0f);
}

TEST(osd_new_step_restarts_timer) {
    OsdClear();
    VolumeOsd o;
    OsdShowVolume("SPOTIFY", 50, 1, false, 1000);
    OsdShowVolume("SPOTIFY", 55, 1, false, 2800);
    CHECK_EQ(OsdGetVolume(4000, 2000, o), 1.0f);
    CHECK_EQ(o.level, 55);
}

TEST(osd_values_are_clamped) {
    OsdClear();
    VolumeOsd o;
    OsdShowVolume("RADIO", -7, -3, false, 1000);
    OsdGetVolume(1000, 2000, o);
    CHECK_EQ(o.level, -1);
    CHECK_EQ(o.direction, -1);
    OsdShowVolume("X", 250, 0, true, 1000);
    OsdGetVolume(1000, 2000, o);
    CHECK_EQ(o.level, 100);
    CHECK(o.failed);
    OsdClear();
    CHECK_EQ(OsdGetVolume(1000, 2000, o), 0.0f);
    OsdShowVolume("X", 10, 1, false, 1000);
    CHECK_EQ(OsdGetVolume(1000, 0, o), 0.0f);  // osd_ms=0: never shown
}

TEST(osd_source_notice) {
    OsdClear();
    VolumeOsd o;
    OsdShowVolume("SPOTIFY", 40, 1, false, 1000);
    OsdShowSource("RADIO", false, 1100);  // replaces the volume panel
    CHECK_EQ(OsdGetVolume(1100, 2000, o), 1.0f);
    CHECK(o.kind == VolumeOsd::Kind::Source);
    CHECK_EQ(o.label, std::string("RADIO"));
    CHECK(!o.failed);
    CHECK_EQ(OsdGetVolume(3100, 2000, o), 0.0f);
    OsdShowSource("SPOTIFY", true, 4000);
    OsdGetVolume(4000, 2000, o);
    CHECK(o.failed);
    OsdShowVolume("SPOTIFY", 45, 1, false, 4100);  // a volume step afterwards is a volume panel again
    OsdGetVolume(4100, 2000, o);
    CHECK(o.kind == VolumeOsd::Kind::Volume);
}

TEST(osd_source_pending) {
    OsdClear();
    VolumeOsd o;
    OsdShowSource("SPOTIFY", false, 1000, true);
    OsdGetVolume(1000, 2000, o);
    CHECK(o.pending);
    OsdShowSource("SPOTIFY", false, 2000);
    OsdGetVolume(2000, 2000, o);
    CHECK(!o.pending);
    OsdShowSource("SPOTIFY", true, 3000, true);  // a failure is never "starting"
    OsdGetVolume(3000, 2000, o);
    CHECK(!o.pending);
}
