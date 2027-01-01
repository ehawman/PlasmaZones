// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
//
// LOCAL COPY. Do not send this file upstream with the pack. It stands in for
// the shared covers.glsl of phosphor-shader-packs, which PlasmaZones 3.7.0 does
// not have, so that effect.frag is the same in both places. Delete it when the
// installed PlasmaZones has a shared covers.glsl.
//
// It gives iCoverCount, iCoverRects, and coverTouchesPolygon():
//   - from the macro PHOSPHOR_DECLARE_COVERS, on the patched 3.7.0 effect
//   - as plain uniforms, on any other KWin effect (0 covers if nothing fills them)
//   - as 0 covers, in previews and in PlasmaZones' own popups
#ifndef PHOSPHOR_COVERS_GLSL
#define PHOSPHOR_COVERS_GLSL

#ifdef PHOSPHOR_DECLARE_COVERS
PHOSPHOR_DECLARE_COVERS
#else

#ifdef PHOSPHOR_KWIN
uniform vec4 iCoverRects[4];
uniform int iCoverCount;
#else
// Macros, so that they do not clash with a newer animation_uniforms.glsl that
// has the two values in its uniform block.
const vec4 kNoCovers[4] = vec4[4](vec4(0.0), vec4(0.0), vec4(0.0), vec4(0.0));
#define iCoverRects kNoCovers
#define iCoverCount 0
#endif

// True when a cover overlaps any part of the polygon whose corners are the
// first n entries of v, in order around the outline. n is 3 to 12. Any simple
// polygon works, also a concave one. The corners are in the same pixels as
// iCoverRects.
bool coverTouchesPolygon(vec2 v[12], int n) {
    for (int i = 0; i < 4; ++i) {
        if (i >= iCoverCount) {
            break;
        }
        vec4 r = iCoverRects[i];
        vec2 m = vec2(0.5 * (r.x + r.z), 0.5 * (r.y + r.w));
        bool inside = false;
        int b = n - 1;
        for (int a = 0; a < n; ++a) {
            vec2 p = v[b];
            vec2 q = v[a];
            b = a;
            // Clip the edge from p to q against the cover. [t0, t1] is the
            // part of the edge inside it.
            float t0 = 0.0;
            float t1 = 1.0;
            float dx = q.x - p.x;
            float dy = q.y - p.y;
            if (abs(dx) < 1.0e-6) {
                if (p.x < r.x || p.x > r.z) {
                    t1 = -1.0;
                }
            } else {
                t0 = max(t0, min((r.x - p.x) / dx, (r.z - p.x) / dx));
                t1 = min(t1, max((r.x - p.x) / dx, (r.z - p.x) / dx));
            }
            if (abs(dy) < 1.0e-6) {
                if (p.y < r.y || p.y > r.w) {
                    t1 = -1.0;
                }
            } else {
                t0 = max(t0, min((r.y - p.y) / dy, (r.w - p.y) / dy));
                t1 = min(t1, max((r.y - p.y) / dy, (r.w - p.y) / dy));
            }
            if (t0 < t1) {
                return true;
            }
            // No edge crosses a cover that lies fully inside the polygon, so
            // test if the middle of the cover is inside.
            if ((p.y > m.y) != (q.y > m.y) && m.x < dx * (m.y - p.y) / dy + p.x) {
                inside = !inside;
            }
        }
        if (inside) {
            return true;
        }
    }
    return false;
}

#endif // PHOSPHOR_DECLARE_COVERS

#endif // PHOSPHOR_COVERS_GLSL
