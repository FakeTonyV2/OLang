#include "engine/runtime_info.hpp"

#include <gtest/gtest.h>

TEST(RuntimeInfoTest, ReportsProjectName) {
    EXPECT_EQ(olang::runtime_name(), "OLang");
}

TEST(RuntimeInfoTest, CompilesWithCpp20OrNewer) {
    EXPECT_GE(olang::cpp_standard(), 202002L);
}
