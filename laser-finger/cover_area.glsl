// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
//
// Helpers for effects that play on the covered part of a window. All positions
// are in logical pixels of the rect that uv spans (uv * iResolution). Include
// this file after animation_uniforms.glsl and covers.glsl.
#ifndef COVER_AREA_GLSL
#define COVER_AREA_GLSL

vec2 rectSize() { return max(iResolution, vec2(1.0)); }
vec2 frameLo() { return iAnchorPosInFbo; }
vec2 frameHi() { return iAnchorPosInFbo + max(iAnchorSize, vec2(1.0)); }

// The pixel was already visible: there are covers, and none of them hid it.
bool wasVisible(vec2 px)
{
    for (int i = 0; i < 4; ++i) {
        if (i >= iCoverCount) {
            break;
        }
        vec4 r = iCoverRects[i];
        if (all(greaterThanEqual(px, r.xy)) && all(lessThanEqual(px, r.zw))) {
            return false;
        }
    }
    return iCoverCount > 0;
}

bool inFrame(vec2 px)
{
    return all(greaterThanEqual(px, frameLo())) && all(lessThanEqual(px, frameHi()));
}

// The part that animates, as (left, top, right, bottom): the whole window, or
// the smallest rect around its covered parts.
vec4 coveredArea()
{
    vec2 lo = frameLo();
    vec2 hi = frameHi();
    if (iCoverCount <= 0) {
        return vec4(lo, hi);
    }
    vec2 a = hi;
    vec2 b = lo;
    for (int i = 0; i < 4; ++i) {
        if (i >= iCoverCount) {
            break;
        }
        a = min(a, iCoverRects[i].xy);
        b = max(b, iCoverRects[i].zw);
    }
    a = clamp(a, lo, hi);
    return vec4(a, max(clamp(b, lo, hi), a + 1.0));
}

// The cursor, or the middle of the area when it is not known.
vec2 cursorOr(vec2 other)
{
    return iMouse.z < 0.0 ? other : frameLo() + iMouse.zw * iAnchorSize;
}

// The window at px, kept off its shadow.
vec4 windowAt(vec2 px)
{
    return surfaceColor(clamp(px, frameLo() + 0.5, frameHi() - 0.5) / rectSize());
}

float luma(vec3 c) { return dot(c, vec3(0.299, 0.587, 0.114)); }

#endif
