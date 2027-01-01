// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
//
// The covering windows at px (logical pixels of the rect that uv spans). Transparent
// when PlasmaZones gives no picture of them. Then the real ones show through, but
// they cannot move. Include this file after cover_area.glsl.
#ifndef COVER_PICTURE_GLSL
#define COVER_PICTURE_GLSL

#ifdef PHOSPHOR_DECLARE_COVER_PICTURE
PHOSPHOR_DECLARE_COVER_PICTURE
#endif

vec4 coverAt(vec2 px)
{
#ifdef PHOSPHOR_DECLARE_COVER_PICTURE
    return coverColor(clamp((px - frameLo()) / max(iAnchorSize, vec2(1.0)), 0.001, 0.999));
#else
    return vec4(0.0);
#endif
}

#endif
