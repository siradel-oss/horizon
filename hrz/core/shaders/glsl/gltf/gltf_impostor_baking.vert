// SPDX-FileCopyrightText: Copyright 2022 Siradel
// SPDX-License-Identifier: MIT

#define varying out

#include "common/maths.glsl"
#include "common/colors.glsl"

#include "gltf/defs.glsl"
#include "gltf/attributes.glsl"

#define varying out
#include "gltf/interface.glsl"

void main()
{
    vec4 position = hrz_prim_transform.transform * vec4(fetch_position(), 1);
    position.xyz += hrz_prim_transform.origin_low.xyz;
    position.xyz += hrz_prim_transform.origin_high.xyz;
    gl_Position = hrz_impostor_bake_frame.proj_matrix * hrz_impostor_bake_frame.view_matrix * position;

    v_normal = normalize(hrz_prim_transform.normal_transform * fetch_normal());
    v_uv_0 = fetch_uv(i_uv_0, hrz_prim_draw.materials[0].texture_transform);
    v_uv_1 = fetch_uv(i_uv_1, hrz_prim_draw.materials[1].texture_transform);
    v_geometry_color = fetch_color();
    v_feature_color = vec4(1.0);
}
