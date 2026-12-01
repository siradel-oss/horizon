// SPDX-FileCopyrightText: Copyright 2022 Siradel
// SPDX-License-Identifier: MIT

#pragma once

// From the paper at https://jcgt.org/published/0003/02/01/
// "Fast" variant of the algorithm
vec2 sign_not_zero(vec2 v)
{
    return vec2((v.x >= 0.0) ? 1.0 : -1.0, (v.y >= 0.0) ? 1.0 : -1.0);
}

vec2 octahedral_encode(vec3 v)
{
    vec2 p = v.xy * (1.0 / (abs(v.x) + abs(v.y) + abs(v.z)));
    return (v.z <= 0.0) ? ((1.0 - abs(p.yx)) * sign_not_zero(p)) : p;
}

vec3 octahedral_decode(vec2 e)
{
    vec3 v = vec3(e.xy, 1.0 - abs(e.x) - abs(e.y));
    if (v.z < 0.0) v.xy = (1.0 - abs(v.yx)) * sign_not_zero(v.xy);
    return normalize(v);
}

vec3 octahedral_decode_packed8(uint data)
{
    uvec2 d = uvec2(data & 255U, (data >> 8) & 255U);
    vec2 v = vec2(d) / 255.0;
    v = -1.0 + 2.0 * v;
    return octahedral_decode(v);
}

vec3 octahedral_decode_packed16(uint data)
{
    uvec2 d = uvec2(data & 65535U, (data >> 16) & 65535U);
    vec2 v = vec2(d) / 65535.0;
    v = -1.0 + 2.0 * v;
    return octahedral_decode(v);
}
