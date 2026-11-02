#include <metronome/version.hpp>

#include <gtest/gtest.h>

TEST(Version, MatchesRelease) {
    EXPECT_EQ(metronome::kVersionMajor, 0);
    EXPECT_EQ(metronome::kVersionMinor, 1);
    EXPECT_EQ(metronome::kVersionPatch, 0);
}
