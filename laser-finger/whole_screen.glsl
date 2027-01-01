// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
//
// For effects that draw on the whole monitor ("fboExtent": "surface"). Then uv spans the
// monitor, and the window's own pixels, shadow included, come from winAt(px). Include
// this file after cover_area.glsl.
#ifndef WHOLE_SCREEN_GLSL
#define WHOLE_SCREEN_GLSL

vec4 winAt(vec2 px)
{
    vec2 at = (px - frameLo()) / max(iAnchorSize, vec2(1.0));
    vec4 rect = (iHasSurfaceLayer != 0) ? iLayerRectInTexture : iAnchorRectInTexture;
    vec2 tex = rect.xy + at * rect.zw;
    if (any(lessThan(tex, vec2(0.0))) || any(greaterThan(tex, vec2(1.0)))) {
        return vec4(0.0);
    }
    return surfaceColor(at);
}

// a over b, both premultiplied.
vec4 over(vec4 a, vec4 b) { return a + b * (1.0 - a.a); }

#endif
