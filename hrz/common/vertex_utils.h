// SPDX-FileCopyrightText: Copyright 2022 Siradel
// SPDX-License-Identifier: MIT

#pragma once

#include <lin_maths.h>

#include <cassert>
#include <cstdint>

namespace hrz
{

template<uint32_t kPrecision = 16>
inline uint32_t octahedral_compress_normal(lm::vec3 normal)
{
    static_assert(kPrecision > 0 && kPrecision <= 16);

    normal /= (std::abs(normal.x) + std::abs(normal.y) + std::abs(normal.z));
    if (normal.z <= 0.0F)
    {
        normal.xy =
            (lm::vec2(1.0F) - lm::abs(lm::vec2(normal.y, normal.x))) * lm::sign_not_zero(normal.xy);
    }

    const lm::vec2 v = lm::vec2(0.5F) + 0.5F * normal.xy;

    static constexpr uint32_t mu = (1U << kPrecision) - 1U;
    lm::uvec2 d = lm::uvec2(lm::floor(v * lm::vec2((float)mu) + lm::vec2(0.5F)));
    return (d.y << kPrecision) | d.x;
}

template<uint32_t kPrecision = 16>
inline lm::vec3 octahedral_decompress_normal(uint32_t packed)
{
    static_assert(kPrecision > 0 && kPrecision <= 16);

    static constexpr uint32_t mu = (1U << kPrecision) - 1U;

    const lm::uvec2 d = lm::uvec2(packed & mu, (packed >> kPrecision) & mu);
    const lm::vec2 v = lm::vec2(d) / (float)mu * 2.0F - 1.0F;

    lm::vec3 n = lm::vec3(v, 1.0F - std::abs(v.x) - std::abs(v.y));
    if (n.z <= 0.0F) n.xy = (1.0F - lm::abs(lm::vec2(v.y, v.x))) * lm::sign_not_zero(v);

    return lm::normalize(n);
}

} // namespace hrz
