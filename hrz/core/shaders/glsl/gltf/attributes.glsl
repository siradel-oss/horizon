// SPDX-FileCopyrightText: Copyright 2021 Siradel
// SPDX-License-Identifier: MIT

#pragma once

#include "common/octahedral.glsl"

layout(location = 0) in vec3 i_position;
layout(location = 1) in vec3 i_normal;
layout(location = 2) in vec4 i_color;
layout(location = 3) in vec2 i_uv_0;
layout(location = 4) in vec2 i_uv_1;

vec3 fetch_position()
{
    return i_position * hrz_prim_draw.geometry.position_compression.scale + hrz_prim_draw.geometry.position_compression.offset;
}

vec3 fetch_normal()
{
    vec3 normal = i_normal * hrz_prim_draw.geometry.normal_compression.scale + hrz_prim_draw.geometry.normal_compression.offset;
    if (hrz_prim_draw.geometry.normal_compression.type == COMPRESSION_OCTAHEDRAL)
    {
        // Oct-encoded data are used in both Draco and Cesium's 3D tiles (i3dm) but both don't use the same
        // projection plane convention.
        // - https://github.com/pmconne/cesium/blob/a4be986c04b863e97e251c3fc6b78f106f7de4d7/Source/Core/AttributeCompression.js#L41
        // - https://github.com/google/draco/blob/7d58126d076bc3f5f9d8c114d1700b7311faecfe/src/draco/compression/attributes/normal_compression_utils.h#L299
        normal = octahedral_decode(normal.xy).zxy;
    }
    return normal;
}

vec4 fetch_color()
{
    return i_color;
}

vec2 fetch_uv(in vec2 uv, in mat3 transform)
{
    return (transform * vec3(uv, 1)).xy;
}
