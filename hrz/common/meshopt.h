// SPDX-FileCopyrightText: Copyright 2026 Siradel
// SPDX-License-Identifier: MIT

#pragma once

#include <cstdint>

namespace hrz
{

enum class MeshoptMode : uint8_t
{
    Attributes,
    Triangles,
    Indices,
};

enum class MeshoptFilter : uint8_t
{
    None,
    Octahedral,
    Quaternion,
    Exponential,
    Color,
};

struct MeshoptBufferViewInfo
{
    size_t byte_offset;
    size_t byte_length;
    size_t byte_stride;
    size_t count;
    MeshoptMode mode;
    MeshoptFilter filter;
};

} // namespace hrz
