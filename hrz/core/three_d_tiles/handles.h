// SPDX-FileCopyrightText: Copyright 2026 Siradel
// SPDX-License-Identifier: MIT

#pragma once

#include <cstdint>

namespace hrz::three_d_tiles
{

using LayerH = uint32_t;
using TilesetH = uint32_t;
using SubtileH = uint32_t;

struct VectorDataLayerRequestId
{
    uint64_t id{};
};

struct VectorDataAttributesRequestId
{
    uint64_t id{};
};

} // namespace hrz::three_d_tiles
