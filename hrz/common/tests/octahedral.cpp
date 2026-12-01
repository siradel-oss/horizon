// SPDX-FileCopyrightText: Copyright 2026 Siradel
// SPDX-License-Identifier: MIT

#include "hrz/common/vertex_utils.h"

#include <gtest/gtest.h>

static const lm::vec3 NormalsToTest[] = {
    lm::vec3(1.0F, 0.0F, 0.0F),
    lm::vec3(-1.0F, 0.0F, 0.0F),
    lm::vec3(0.0F, 1.0F, 0.0F),
    lm::vec3(0.0F, -1.0F, 0.0F),
    lm::vec3(0.0F, 0.0F, 1.0F),
    lm::vec3(0.0F, 0.0F, -1.0F),
    lm::normalize(lm::vec3(0.0F, 1.0F, -1.0F)),
    lm::normalize(lm::vec3(1.0F, 0.0F, -1.0F)),
    lm::normalize(lm::vec3(0.0F, -1.0F, -1.0F)),
    lm::normalize(lm::vec3(-1.0F, 0.0F, -1.0F)),
    lm::normalize(lm::vec3(1.0F, 1.0F, 1.0F)),
    lm::normalize(lm::vec3(-1.0F, 1.0F, 0.7F)),
    lm::normalize(lm::vec3(1.0F, -1.0F, 1.0F)),
    lm::normalize(lm::vec3(1.0F, 0.3F, -1.0F)),
    lm::normalize(lm::vec3(-1.0F, -1.0F, 1.0F)),
    lm::normalize(lm::vec3(-0.5F, 1.0F, -1.0F)),
    lm::normalize(lm::vec3(1.0F, -0.4F, -1.0F)),
    lm::normalize(lm::vec3(-1.0F, -1.0F, -1.0F)),
};

TEST(OctahedralEncoding, encoding_16bit)
{
    for (const lm::vec3& normal : NormalsToTest)
    {
        SCOPED_TRACE(
            "Testing normal: " + std::to_string(normal.x) + ", " + std::to_string(normal.y) + ", "
            + std::to_string(normal.z));

        const uint32_t packed = hrz::octahedral_compress_normal(normal);
        const lm::vec3 decoded = hrz::octahedral_decompress_normal(packed);

        EXPECT_NEAR(decoded.x, normal.x, 1e-4F);
        EXPECT_NEAR(decoded.y, normal.y, 1e-4F);
        EXPECT_NEAR(decoded.z, normal.z, 1e-4F);
    }
}

TEST(OctahedralEncoding, encoding_8bit)
{
    for (const lm::vec3& normal : NormalsToTest)
    {
        SCOPED_TRACE(
            "Testing normal: " + std::to_string(normal.x) + ", " + std::to_string(normal.y) + ", "
            + std::to_string(normal.z));

        const uint32_t packed = hrz::octahedral_compress_normal<8>(normal);
        const lm::vec3 decoded = hrz::octahedral_decompress_normal<8>(packed);

        EXPECT_NEAR(decoded.x, normal.x, 0.05);
        EXPECT_NEAR(decoded.y, normal.y, 0.05);
        EXPECT_NEAR(decoded.z, normal.z, 0.05);
    }
}
