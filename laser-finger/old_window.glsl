// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
//
// The starting picture. When a window is maximized, restored, or snapped, it is the
// window at its old place and size, so an effect can take the old one down while it
// builds the new one up. Include this file after cover_area.glsl and whole_screen.glsl,
// and after cover_picture.glsl if the effect uses it.
//
// Reading iFromRect tells PlasmaZones that the effect shows the change of place itself,
// so the window does not slide or stretch on its own.
#ifndef OLD_WINDOW_GLSL
#define OLD_WINDOW_GLSL

#include <old_content.glsl>

#ifdef PHOSPHOR_KWIN
uniform vec4 iFromRect;
uniform vec4 iToRect;
#endif
#ifdef PHOSPHOR_FOLLOWS_OUTPUTS
uniform vec4 iOldFrameRect; // the old frame in uOldWindow, 0 without a picture
#endif

// The old place, as (left, top, right, bottom).
vec4 oldRect()
{
    vec2 lo = frameLo() + iFromRect.xy - iToRect.xy;
    return vec4(lo, lo + iFromRect.zw);
}

bool resizing()
{
    return iFromRect.z >= 1.0 && iFromRect.w >= 1.0 && iToRect.z >= 1.0
        && distance(iFromRect.xy, iToRect.xy) + distance(iFromRect.zw, iToRect.zw) > 2.0;
}

// The old window at px, with its shadow. Without a picture from before the change, the
// live window stands in, fitted to the old place.
vec4 oldWinAt(vec2 px)
{
    vec4 r = oldRect();
    vec2 card = (px - r.xy) / max(r.zw - r.xy, vec2(1.0));
#ifdef PHOSPHOR_FOLLOWS_OUTPUTS
    if (iHasOldWindow != 0 && iOldFrameRect.z > 0.0) {
        vec2 tex = iOldFrameRect.xy + card * iOldFrameRect.zw;
        if (any(lessThan(tex, vec2(0.0))) || any(greaterThan(tex, vec2(1.0)))) {
            return vec4(0.0);
        }
        return texture(uOldWindow, vec2(tex.x, 1.0 - tex.y)) * iOldWindowOpacity;
    }
#endif
    if (any(lessThan(card, vec2(0.0))) || any(greaterThan(card, vec2(1.0)))) {
        return vec4(0.0);
    }
    return winAt(frameLo() + card * iAnchorSize);
}

// The part that animates: the covered part, or the old and the new place together.
vec4 wholeArea()
{
    if (!resizing()) {
        return coveredArea();
    }
    vec4 r = oldRect();
    return vec4(min(r.xy, frameLo()), max(r.zw, frameHi()));
}

bool inArea(vec2 px)
{
    if (!resizing()) {
        return inFrame(px);
    }
    vec4 a = wholeArea();
    return all(greaterThanEqual(px, a.xy)) && all(lessThanEqual(px, a.zw));
}

// What to draw at px while nothing has happened there yet. Transparent where the real
// thing still shows through from under this window.
vec4 stillAt(vec2 px)
{
    return resizing() ? oldWinAt(px) : (wasVisible(px) ? winAt(px) : vec4(0.0));
}

#ifdef COVER_PICTURE_GLSL
// The same as a picture, to bend or to move.
vec4 beforeAt(vec2 px)
{
    return resizing() ? oldWinAt(px) : (wasVisible(px) ? winAt(px) : (inFrame(px) ? coverAt(px) : vec4(0.0)));
}
#endif

#endif
