// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
//
// Laser Finger: a beam from the cursor cuts the covering windows where they go past an edge
// of this window. The cut can be one side, two sides, or a whole hole. The loose piece
// falls off the screen, and the hot edge cools. A covering window that goes past no edge is
// cut once, across or from top to bottom, and falls in two halves.
//
// The beam cuts only what shows. When a covering window is partly behind another one, that
// is the strip beside it. The strip comes loose along the edge of the window in front.
//
// There is one beam. It cuts one covering window after the other, and each piece falls when
// its own cut is done.
//
// Something is always cut and falls:
//   - When this window goes away, the beam cuts it in two.
//   - When this window opens or comes back below other windows, the beam cuts it free.
//   - When a part of this window comes to the bare desktop, the window slams into place first,
//     with hot edges. It does that behind the other windows, which do not move.
//   - A menu, or another window that small, slams down on top of the windows below it.
//   - On a restore, the beam cuts the large window in two, and this one slams into place while
//     the halves fall. On a snap, the beam cuts out the window in its old place.
//   - On a maximize, nothing is cut. The large window slams down on the small one.
//
// A piece falls in one of several ways, at random. It tips over, hangs on the last bit that
// was cut, slides down the cut, or spins.
//
// A piece starts to burn away from its hot edges when it is clear of the window that it was
// cut from. A piece that leaves the screen first does not burn.

#include <animation_uniforms.glsl>
#include <noise.glsl>
#include "covered_area.glsl"
#include "backdrop.glsl"

// Each value below comes from a local PlasmaZones build. Without it, the effect does less.
#ifdef PHOSPHOR_DECLARE_CURSOR
PHOSPHOR_DECLARE_CURSOR
#else
const vec2 iCursorInFrame = vec2(0.0);
#endif
#ifdef PHOSPHOR_DECLARE_UNDER
PHOSPHOR_DECLARE_UNDER
#else
const vec4 iUnderRects[4] = vec4[4](vec4(0.0), vec4(0.0), vec4(0.0), vec4(0.0));
const int iUnderCount = 0;
#endif
#ifdef PHOSPHOR_DECLARE_LEG_SECONDS
PHOSPHOR_DECLARE_LEG_SECONDS
#else
const float iLegSeconds = 0.0;  // not known
#endif
#ifdef PHOSPHOR_DECLARE_DRAG
PHOSPHOR_DECLARE_DRAG
#else  // a PlasmaZones build without the held drag
const vec4 iDrag = vec4(-1.0, -1.0, 0.5, 0.5);
const vec4 iDropFrom = vec4(0.0);
const vec4 iDropTo = vec4(0.0);
const float iDragBegan = 0.0;
#endif
#ifdef PHOSPHOR_DECLARE_DRAG_TRAIL // the preview in the settings has no iMoveTrail
PHOSPHOR_DECLARE_DRAG_TRAIL
#endif

// a over b, both premultiplied.

// The beam and the fall have a speed of their own, so a short cut is quick and a long one
// takes longer. The length of the animation in the settings is the limit. A cut that takes
// longer goes faster to fit.
const float kBeam = 4200.0; // pixels per second
const float kGravity = 8000.0; // pixels per second, each second

float gStart = 0.0; // when the cuts start, as a share of the whole
float gCut = 0.50; // when they are done
float gHit = 0.24; // when a window that slams in behind other windows is in its place
const float kEnd = 0.97; // when the pieces are gone

// The share of its own length that the effect has played.
float played(float t, float need)
{
    float seconds = (iLegSeconds > 0.0 ? iLegSeconds : 1.0) * max(p_speed, 0.1);
    return clamp(t * max(seconds / need, 1.0), 0.0, 1.0);
}

float pick(float n) { return hash12(vec2(n * 7.3 + 1.7, floor(iLegSeed * 991.0) + 0.5)); }

// The beam comes from the cursor, also when the cursor is outside this window. When
// the host does not give the cursor, it comes from the middle of the bottom edge.
vec2 beamFrom()
{
#ifdef PHOSPHOR_KWIN
    if (iCursorInFrame != vec2(0.0)) {
        return frameLo() + iCursorInFrame * frameSize();
    }
#endif
    return vec2(0.5 * (frameLo().x + frameHi().x), frameHi().y);
}

// What is cut: parts of the covering windows, the place of a window that appears or
// changes its size, or this window itself, which leaves.
const int kCovers = 0;
const int kAppears = 1;
const int kResizes = 2;
const int kLeaves = 3;
const int kUnders = 4; // like kCovers, when this window comes back over other windows

const float kNear = 12.0; // edges this close are the same edge, because windows in a layout rarely fit to the pixel

// Whether another window is really in the way of this one, and not only at its edge.
bool blocked()
{
    bool found = false;
    for (int j = 0; j < min(iUnderCount, 4); ++j) {
        vec2 overlap = min(iUnderRects[j].zw, frameHi()) - max(iUnderRects[j].xy, frameLo());
        found = found || min(overlap.x, overlap.y) > kNear;
    }
    return found;
}

// Whether a part of this window comes to the bare desktop, with no other window in the way.
bool landsOnDesktop()
{
    vec2 a = frameLo() + kNear;
    vec2 b = frameHi() - kNear;
    for (int k = 0; k < 81; ++k) {
        vec2 p = mix(a, b, vec2(float(k % 9), float(k / 9)) / 8.0);
        bool seen = all(greaterThan(p, vec2(0.0))) && all(lessThan(p, rectSize()));
        for (int j = 0; seen && j < min(iUnderCount, 4); ++j) {
            seen = !(all(greaterThan(p, iUnderRects[j].xy)) && all(lessThan(p, iUnderRects[j].zw)));
        }
        if (seen) {
            return true;
        }
    }
    return false;
}

// Whether this window is as small as a menu. Some apps, such as Steam, open their menus as
// plain windows, so the size is all there is to go by. In the small preview of the settings,
// every window is that small, and none of them is a menu.
bool menuSized()
{
    vec2 s = frameSize();
    return min(rectSize().x, rectSize().y) > 500.0 && s.x <= 400.0 && s.y <= 700.0 && s.x * s.y <= 120000.0;
}

// Whether the window grows over its old place, as on a maximize, or gets smaller within it,
// as on a restore. findChange() sets them.
bool gGrows = false;
bool gShrinks = false;

int kindOf()
{
    return iIsReversed == 1 ? kLeaves : (resizing() ? kResizes : (iCoverCount > 0 ? kCovers : (blocked() && !menuSized() ? kUnders : kAppears)));
}

bool holds(vec4 a, vec4 b) { return all(lessThanEqual(a.xy, b.xy + 8.0)) && all(greaterThanEqual(a.zw, b.zw - 8.0)); }

// Whether r takes up the screen, but for the panels.
bool fills(vec4 r) { return all(greaterThan(r.zw - r.xy, 0.85 * rectSize())); }

// A window that hangs over a panel or an edge of the screen sticks out of its maximized
// place, so that one does not have to hold all of it.
void findChange(int kind)
{
    vec4 f = vec4(frameLo(), frameHi());
    gGrows = kind == kResizes && (holds(f, oldRect()) || (fills(f) && !fills(oldRect())));
    gShrinks = kind == kResizes && !gGrows && (holds(oldRect(), f) || (fills(oldRect()) && !fills(f)));
}

// The pieces of a resize: the larger place, and the other one too when it sticks out.
int pieceCount(int kind)
{
    if (kind == kCovers) {
        return min(iCoverCount, 4);
    }
    if (kind == kUnders) {
        return min(iUnderCount, 4);
    }
    vec4 f = vec4(frameLo(), frameHi());
    return kind == kResizes && !gGrows && !gShrinks ? 2 : 1;
}

vec4 pieceRect(int kind, int i)
{
    if (kind == kCovers) {
        return iCoverRects[i];
    }
    if (kind == kUnders) {
        return iUnderRects[i];
    }
    vec4 f = vec4(frameLo(), frameHi());
    return gShrinks || (kind == kResizes && i == 1) ? oldRect() : f;
}

// What can be seen of each covering window, when the ones before it in the list are taken
// away. gPart is its place on this window. gSeam is the side where it goes on behind another
// one (0 top, 1 right, 2 bottom, 3 left), or -1. gMode is kSides when it shows on two sides
// of the one in front, with gGap as the place of that one, and kGone when nothing is left.
// gBy is the one that hides the rest.
const int kOne = 0;
const int kSides = 1; // left and right
const int kEnds = 2; // above and below
const int kGone = 3;
vec4 gPart[4];
vec4 gGap[4];
int gSeam[4];
int gMode[4];
int gBy[4];

void findParts(int kind, int count)
{
    vec2 lo = frameLo();
    vec2 hi = frameHi();
    for (int i = 0; i < 4; ++i) {
        gPart[i] = vec4(0.0);
        gGap[i] = vec4(0.0);
        gSeam[i] = -1;
        gMode[i] = kOne;
        gBy[i] = 0;
        if (i >= count) {
            continue;
        }
        vec4 r = pieceRect(kind, i);
        gPart[i] = r;
        if (kind != kCovers && kind != kUnders) {
            continue;
        }
        vec4 a = vec4(clamp(r.xy, lo, hi), clamp(r.zw, lo, hi));
        for (int j = 0; j < i; ++j) {
            vec4 q = pieceRect(kind, j);
            if (q.z <= a.x || q.x >= a.z || q.w <= a.y || q.y >= a.w) {
                continue; // they do not meet
            }
            bvec4 over = bvec4(q.x <= a.x + kNear, q.y <= a.y + kNear, q.z >= a.z - kNear, q.w >= a.w - kNear);
            if (all(over)) {
                gMode[i] = kGone;
                gBy[i] = j;
                break;
            }
            if (gMode[i] != kOne) {
                continue;
            }
            if (over.y && over.w) { // as high as this one
                gBy[i] = j;
                if (over.x) {
                    a.x = q.z;
                    gSeam[i] = 3;
                } else if (over.z) {
                    a.z = q.x;
                    gSeam[i] = 1;
                } else {
                    gMode[i] = kSides;
                    gGap[i] = q;
                }
            } else if (over.x && over.z) { // as wide
                gBy[i] = j;
                if (over.y) {
                    a.y = q.w;
                    gSeam[i] = 0;
                } else if (over.w) {
                    a.w = q.y;
                    gSeam[i] = 2;
                } else {
                    gMode[i] = kEnds;
                    gGap[i] = q;
                }
            }
        }
        gPart[i] = a;
    }
}

// The picture on a piece.
vec4 pieceAt(int kind, vec2 p)
{
    if (kind == kLeaves) {
        return winAt(p);
    }
    if (gShrinks) {
        return oldWinAt(p);
    }
    vec4 under = backdropAt(p);
    return kind == kResizes ? over(oldWinAt(p), under) : under;
}

// Whether r is cut from top to bottom, and not from side to side. Picked at random, but a long
// strip is always cut the short way.
bool upright(vec4 r, int i)
{
    float shape = (r.z - r.x) / max(r.w - r.y, 1.0);
    return shape > 2.5 || (shape > 0.4 && pick(float(i) * 5.0 + 13.0) < 0.5);
}

// One line across r, at a random slant.
vec4 slice(vec4 r, int i)
{
    float n = float(i) * 5.0;
    float mid = 0.5 + 0.14 * (pick(n + 1.0) - 0.5);
    float rise = mix(0.10, 0.30, pick(n + 2.0)) * (pick(n + 3.0) < 0.5 ? -1.0 : 1.0);
    vec4 c = vec4(r.x, mix(r.y, r.w, mid + rise), r.z, mix(r.y, r.w, mid - rise));
    if (upright(r, i)) {
        rise *= 0.8 * min((r.w - r.y) / max(r.z - r.x, 1.0), 1.0); // about as steep on a wide window
        c = vec4(mix(r.x, r.z, mid + rise), r.y, mix(r.x, r.z, mid - rise), r.w);
    }
    return pick(n + 4.0) < 0.5 ? c : c.zwxy; // from the left or from the right
}

// The cuts through cover i, in order, as lines from .xy to .zw. part gets the piece of
// the cover that lies on this window. Returns how many cuts there are.
int cutsOf(int kind, int i, out vec4 cuts[4], out vec4 part, out bool halves)
{
    vec4 r = pieceRect(kind, i);
    if (kind == kLeaves || gShrinks) { // in two
        part = r;
        cuts = vec4[4](slice(r, i), vec4(0.0), vec4(0.0), vec4(0.0));
        halves = true;
        return 1;
    }
    if (kind != kCovers && kind != kUnders) { // all the way around
        part = r;
        vec4 e = r + vec4(1.5, 1.5, -1.5, -1.5);
        cuts = vec4[4](e.xyzy, e.zyzw, e.zwxw, e.xwxy);
        halves = false;
        return 4;
    }
    vec2 lo = frameLo();
    vec2 hi = frameHi();
    part = gPart[i];
    // The sides where it hangs over an edge of this window.
    bool cut[4] = bool[4](r.y < lo.y - kNear && part.y < lo.y + 1.0, r.z > hi.x + kNear && part.z > hi.x - 1.0,
        r.w > hi.y + kNear && part.w > hi.y - 1.0, r.x < lo.x - kNear && part.x < lo.x + 1.0);
    vec4 line[4] = vec4[4](part.xyzy, part.zyzw, part.zwxw, part.xwxy); // clockwise from the top left
    cuts = vec4[4](vec4(0.0), vec4(0.0), vec4(0.0), vec4(0.0));
    halves = gMode[i] != kOne;
    if (halves) { // two strips, each cut where it hangs over, or along the window in front
        vec4 g = gGap[i];
        bool sides = gMode[i] == kSides;
        cuts[0] = sides ? (cut[3] ? line[3] : vec4(g.x, part.w, g.x, part.y)) : (cut[0] ? line[0] : vec4(part.x, g.y, part.z, g.y));
        cuts[1] = sides ? (cut[1] ? line[1] : vec4(g.z, part.y, g.z, part.w)) : (cut[2] ? line[2] : vec4(part.z, g.w, part.x, g.w));
        return 2;
    }
    int first = 0;
    for (int k = 0; k < 4; ++k) {
        if (cut[k] && !cut[(k + 3) % 4]) {
            first = k;
        }
    }
    int n = 0;
    for (int k = 0; k < 4; ++k) {
        int j = (first + k) % 4;
        if (cut[j]) {
            cuts[n++] = line[j];
        }
    }
    if (n == 0 && gSeam[i] >= 0) { // a strip comes loose along the window in front
        cuts[0] = line[gSeam[i]];
        return 1;
    }
    halves = n == 0;
    if (halves) {
        cuts[0] = slice(part, i);
        n = 1;
    }
    return n;
}

float cutLength(vec4 cuts[4], int n)
{
    float sum = 0.0;
    for (int k = 0; k < n; ++k) {
        sum += length(cuts[k].zw - cuts[k].xy);
    }
    return max(sum, 1.0);
}

vec2 cutPoint(vec4 cuts[4], int n, float s)
{
    for (int k = 0; k < n; ++k) {
        float len = length(cuts[k].zw - cuts[k].xy);
        if (s <= len || k == n - 1) {
            return mix(cuts[k].xy, cuts[k].zw, clamp(s / max(len, 1.0), 0.0, 1.0));
        }
        s -= len;
    }
    return cuts[0].xy;
}

// (pixels to the nearest cut, how far along the cuts that place is)
vec2 nearCut(vec4 cuts[4], int n, vec2 p)
{
    vec2 best = vec2(1.0e5, 0.0);
    float s = 0.0;
    for (int k = 0; k < n; ++k) {
        vec2 a = cuts[k].xy;
        vec2 d = cuts[k].zw - a;
        float len = max(length(d), 1.0);
        float h = clamp(dot(p - a, d) / (len * len), 0.0, 1.0);
        float far = length(p - a - d * h);
        if (far < best.x) {
            best = vec2(far, s + h * len);
        }
        s += len;
    }
    return best;
}

vec3 molten(float heat)
{
    return vec3(1.0, 0.30, 0.04) * smoothstep(0.0, 0.45, heat) + vec3(0.25, 0.62, 0.30) * smoothstep(0.35, 0.85, heat)
        + vec3(0.0, 0.10, 0.60) * smoothstep(0.75, 1.0, heat);
}

// An end of a cut that lies in an earlier piece is moved to the edge of that piece, which
// is cut on its own. Without this, the beam would cut the same edge twice, or cut where
// another window is in front.
vec4 trimmed(vec4 cut, vec4 r)
{
    vec2 d = cut.zw - cut.xy;
    d = mix(d, vec2(1.0e-3), lessThan(abs(d), vec2(1.0e-3)));
    vec2 a = (r.xy - 2.0 - cut.xy) / d;
    vec2 b = (r.zw + 2.0 - cut.xy) / d;
    float from = max(min(a.x, b.x), min(a.y, b.y));
    float to = min(max(a.x, b.x), max(a.y, b.y));
    if (from >= to || to <= 0.0 || from >= 1.0) {
        return cut;
    }
    if (from <= 0.0) {
        return to >= 1.0 ? cut.xyxy : vec4(mix(cut.xy, cut.zw, to), cut.zw);
    }
    return to >= 1.0 ? vec4(cut.xy, mix(cut.xy, cut.zw, from)) : cut;
}

// As cutsOf, for the one beam: without what an earlier piece has cut already, and from the
// other end when back is true.
int beamCuts(int kind, int i, bool back, out vec4 cuts[4], out vec4 part, out bool halves)
{
    int n = cutsOf(kind, i, cuts, part, halves);
    if (gMode[i] == kOne && gSeam[i] < 0) { // the edge along a window in front stays
        for (int k = 0; k < n; ++k) {
            for (int j = 0; j < i; ++j) {
                cuts[k] = trimmed(cuts[k], pieceRect(kind, j));
            }
        }
    }
    if (back) {
        vec4 was[4] = cuts;
        for (int k = 0; k < n; ++k) {
            cuts[k] = was[n - 1 - k].zwxy;
        }
    }
    return n;
}

float toSegment(vec2 p, vec2 a, vec2 b)
{
    vec2 d = b - a;
    return length(p - a - d * clamp(dot(p - a, d) / max(dot(d, d), 1.0), 0.0, 1.0));
}

float outOf(vec2 p, vec4 r)
{
    vec2 o = max(r.xy - p, p - r.zw);
    return max(o.x, o.y);
}

bool hasPicture()
{
    return iHasBackdrop != 0;
}

mat2 turned(float a) { return mat2(cos(a), sin(a), -sin(a), cos(a)); } // clockwise on the screen

// How a piece falls. go is 0 to 1 and side is 1 for a lower half, -1 for an upper one, and 0
// for a whole piece. .x is the turn around the middle, .yz is the way the middle has gone.
vec3 fallOf(int way, float go, float side, vec2 mid, vec2 size, vec4 lastCut, float loose, float deep)
{
    float fall = go * go; // plain gravity
    vec2 down = vec2(0.0, deep);
    vec2 pin = lastCut.zw; // where the beam stopped: the last bit that holds
    if (way == 1) { // it swings on the last bit, and then that breaks
        float hold = 0.46;
        float x = min(go / hold, 1.0);
        float most = (mid.x < pin.x ? -1.0 : 1.0) * clamp(70.0 / max(length(mid - pin), 1.0), 0.12, 0.42);
        vec2 arm = mid - pin;
        float free = max(go - hold, 0.0) / (1.0 - hold);
        vec2 swung = turned(most * x * x) * arm - arm;
        vec2 speed = (turned(most) * arm - turned(most * 0.96) * arm) / 0.02 * (1.0 - hold) / hold;
        return vec3(most * (x * x + 1.9 * free), swung + speed * free + down * free * free);
    }
    if (way == 2 && side < -0.5) { // the upper half slides down the cut, and over the end
        vec2 slope = normalize(lastCut.zw - lastCut.xy);
        slope *= slope.y < 0.0 ? -1.0 : 1.0;
        float leave = 0.50;
        float x = min(go / leave, 1.0);
        float free = max(go - leave, 0.0) / (1.0 - leave);
        float far = 0.34 * size.x;
        vec2 gone = slope * far * (x * x + 2.0 * free * (1.0 - leave) / leave);
        return vec3((slope.x < 0.0 ? -1.0 : 1.0) * 0.55 * free * (0.35 + free), gone + down * free * free);
    }
    if (way == 3) { // it drops with a spin
        float dir = side == 0.0 ? -loose : (side > 0.0 ? 0.3 : -1.0) * loose;
        return vec3(dir * (0.10 * go + 0.95 * fall), down * fall);
    }
    float dir = side == 0.0 ? loose : side * loose; // it tips over
    return vec3(dir * (0.05 * smoothstep(0.0, 0.25, go) + 0.42 * fall), down * fall);
}

// Sparks from a place, 0 to 1 over their life.
float spark(vec2 px, vec2 from, float id, float life, vec2 push)
{
    if (life <= 0.0 || life >= 1.0) {
        return 0.0;
    }
    vec2 fly = (hash22(vec2(id, 9.0 + floor(iLegSeed * 99.0))) - vec2(0.5, 0.72)) * vec2(210.0, 170.0) + push;
    vec2 a = from + fly * life + vec2(0.0, 160.0) * life * life;
    vec2 b = a - (fly + vec2(0.0, 320.0) * life) * 0.07;
    return exp(-toSegment(px, a, b) / 0.9) * (1.0 - life);
}

// The point of the edge of f that is s pixels along it.
vec2 onEdge(vec4 f, float s)
{
    vec2 size = f.zw - f.xy;
    return s < size.x ? vec2(f.x + s, f.y)
        : s < size.x + size.y ? vec2(f.z, f.y + s - size.x)
        : s < 2.0 * size.x + size.y ? vec2(f.z - (s - size.x - size.y), f.w)
                                    : vec2(f.x, f.w - (s - 2.0 * size.x - size.y));
}

// How much of the screen a window takes up, 0 for a small one and 1 for a maximized one.
float bigness(vec2 size)
{
    vec2 share = size / max(rectSize(), vec2(1.0));
    return smoothstep(0.35, 0.80, max(share.x, share.y));
}

// This window at the place f, in front of the screen: larger by scale around mid. after is
// the time since it hit the screen at that place, below 0 before that, and force is how hard
// it hit. Its edge is hot, and cools after the hit. light gets the sparks.
vec4 inFront(vec2 px, vec4 f, vec2 mid, float scale, float solid, float heat, float after, float force, out vec3 light)
{
    vec2 size = f.zw - f.xy;
    float shake = after < 0.0 ? 0.0 : force * exp(-after / 0.055) * (1.0 - smoothstep(0.24, 0.34, after));
    scale -= mix(0.022, 0.007, bigness(size)) * shake * cos(after * 42.0); // a short dent, and a shake that dies out
    vec2 jolt = 9.0 * shake * vec2(sin(after * 105.0), cos(after * 82.0)) * vec2(pick(1.0) < 0.5 ? -1.0 : 1.0, 1.0);
    vec2 at = mid + (px - mid - jolt) / scale;
    vec4 c = winAt(frameLo() + (at - f.xy) / size * (frameHi() - frameLo())) * solid;

    float rim = -outOf(at, f) * scale;
    vec3 line = molten(heat * mix(1.0, 0.55, smoothstep(0.8, 3.0, rim))) * c.a;
    float show = smoothstep(4.6, 3.8, rim) * step(-0.5, rim) * smoothstep(0.22, 0.48, heat) * min(p_heat, 1.0);
    c.rgb = mix(c.rgb, min(line, vec3(1.0)), show);

    // Sparks burst out from under all four edges.
    light = vec3(0.0);
    float beside = outOf(px, f);
    if (force > 0.0 && after > 0.0 && after < 0.34 && beside > -260.0) {
        float around = 2.0 * (size.x + size.y);
        vec2 center = 0.5 * (f.xy + f.zw);
        for (int k = 0; k < 44; ++k) {
            float id = float(k);
            vec2 from = onEdge(f, (id + hash12(vec2(id, 4.0))) / 44.0 * around);
            vec2 away = normalize((from - center) / size) * mix(120.0, 330.0, hash12(vec2(id, 8.0)));
            vec2 room = min(from, iResolution.xy - from);
            bool inward = min(room.x, room.y) < 60.0; // at the edge of the screen, they fly in
            if (inward != (beside < 0.0)) {
                continue;
            }
            away *= inward ? -1.0 : 1.0;
            light += vec3(1.0, 0.68, 0.30) * 1.5 * force * p_sparks * spark(px, from, id, after / mix(0.16, 0.32, hash12(vec2(id, 6.0))), away);
        }
    }
    return c;
}

// This window comes from in front of the screen, and slams into place. x is 0 to 1 until the
// hit, faster and faster, and after is the time since the hit, in parts of kSlam.
const float kSlam = 0.85; // seconds
const float kFly = 0.24; // seconds from the first sight of it to the hit
vec4 slam(vec2 px, float x, float after, out vec3 light)
{
    // A large window comes from close by. From far away, its text would fill the screen. A
    // window that changes its size was there before, so it does not fade in over itself.
    bool same = gGrows || gShrinks;
    float rise = mix(0.95, 0.05, bigness(frameSize()));
    rise = same ? min(rise, 0.20) : rise;
    return inFront(px, vec4(frameLo(), frameHi()), 0.5 * (frameLo() + frameHi()), 1.0 + rise * (1.0 - x * x * (0.25 + 0.75 * x)),
                   smoothstep(0.0, same ? 0.14 : 0.62, x), 0.95 * exp(-after / 0.17), x < 1.0 ? -1.0 : after, 1.0, light);
}

// The same where nothing has to be cut. below is what was there until the hit.
vec4 slams(vec2 px, float t, vec4 below)
{
    t = played(t, kSlam);
    const float hit = 0.32;
    vec3 light;
    vec4 c = slam(px, min(t / hit, 1.0), max(t - hit, 0.0), light);
    float solid = clamp(max(light.r, max(light.g, light.b)), 0.0, 1.0);
    return over(vec4(clampLight(c.rgb + light), c.a + solid * (1.0 - c.a)), below * (1.0 - step(hit, t)));
}

// Where the window was some seconds ago, from where it is now.
vec2 movedSince(float ago)
{
#ifdef PHOSPHOR_KWIN
    float k = ago / 0.015;
    int i = int(min(k, 14.0));
    return mix(iMoveTrail[i], iMoveTrail[i + 1], min(k - float(i), 1.0)) - iMoveVelocity * max(ago - 0.225, 0.0);
#elif defined(PHOSPHOR_DECLARE_DRAG_TRAIL)
    return dragMovedSince(ago);
#else
    return vec2(0.0);
#endif
}

// While the window hangs in front of the screen, sparks come off its edges and fall onto the
// screen. They get smaller as they go away from the viewer, and go out where they land.
vec3 falling(vec2 px, vec4 f, vec2 mid, float scale, float time)
{
    vec3 light = vec3(0.0);
    vec2 size = f.zw - f.xy;
    vec2 center = 0.5 * (f.xy + f.zw);
    for (int k = 0; k < 26; ++k) {
        float id = float(k);
        float span = mix(0.42, 0.80, hash12(vec2(id, 31.0)));
        float turn = time / span + hash12(vec2(id, 32.0));
        float n = floor(turn);
        float x = turn - n;
        float age = x * span;
        if (age > time) { // from before the window was picked up
            continue;
        }
        vec2 rnd = hash22(vec2(id + 0.5, n * 3.1 + 7.0));
        vec2 edge = onEdge(f, rnd.x * 2.0 * (size.x + size.y));
        vec2 high = mid + (edge - mid) * scale + movedSince(age);
        vec2 away = normalize((edge - center) / size) * mix(14.0, 58.0, rnd.y);
        float land = min(x / 0.82, 1.0);
        vec2 at = high + away * land + vec2(0.0, 46.0) * land * land;
        vec2 was = high + away * max(land - 0.10, 0.0) + vec2(0.0, 46.0) * max(land - 0.10, 0.0) * max(land - 0.10, 0.0);
        float wide = mix(1.7, 0.7, land);
        float glow = exp(-toSegment(px, at, was) / wide) * mix(1.0, 0.65, land) * (1.0 - smoothstep(0.82, 0.90, x));
        float hit = max(x - 0.82, 0.0) / 0.18; // a small glint where it lands
        glow += step(0.82, x) * 0.8 * (1.0 - hit) * exp(-length((px - at) * vec2(1.0, 1.9)) / (1.0 + 4.0 * hit));
        light += mix(vec3(1.0, 0.74, 0.36), vec3(1.0, 0.42, 0.12), x) * glow;
    }
    return light * 1.25 * p_sparks;
}

// A drag. The window comes up toward the viewer, where the pointer holds it, and the screen
// shows through it. When it is let go, it slams down onto the place that it gets. held is the
// time since it came up.
const float kLift = 0.24; // seconds
const float kDown = 0.17; // seconds from there to the hit
vec4 dragged(vec2 px, float held)
{
    float fast = max(1.05 / max(iLegSeconds > 0.0 ? iLegSeconds : 1.0, 0.1), 1.0) * max(p_speed, 0.1);
    float landing = iDrag.y * fast;
    float up = smoothstep(0.0, 1.0, (held - max(iDrag.y, 0.0)) / kLift);
    float x = clamp(landing / kDown, 0.0, 1.0);
    float down = x * x * (0.25 + 0.75 * x);
    vec4 from = vec4(frameLo() + iDropFrom.xy, frameLo() + iDropFrom.xy + max(iDropFrom.zw, vec2(1.0)));
    vec4 to = vec4(frameLo() + iDropTo.xy, frameLo() + iDropTo.xy + max(iDropTo.zw, vec2(1.0)));
    vec4 f = mix(from, to, down);
    vec2 mid = mix(f.xy, f.zw, iDrag.zw);
    float high = up * (1.0 - down);
    // A window that was hardly picked up, and did not go anywhere, does not slam.
    float force = max(up, smoothstep(8.0, 60.0, distance(from.xy, to.xy) + distance(from.zw, to.zw)));
    float after = landing - kDown;
    vec3 light;
    vec4 c = inFront(px, f, mid, 1.0 + 0.11 * high, 1.0 - 0.34 * high, after < 0.0 ? 0.30 * up : 0.95 * force * exp(-after / 0.17),
                     after < 0.0 ? -1.0 : after, force, light);
    vec3 drops = falling(px, f, mid, 1.0 + 0.11 * high, held) * up * (1.0 - x);
    light += drops * (1.0 - c.a);
    float solid = clamp(max(light.r, max(light.g, light.b)), 0.0, 1.0);
    return vec4(clampLight(c.rgb + light), c.a + solid * (1.0 - c.a));
}

vec4 pTransition(vec2 uv, float t)
{
    vec2 px = uv * rectSize();
    bool drag = iDrag.x >= 0.0;
    if (drag && (iCoverCount == 0 || iDrag.x > 3.0)) {
        return dragged(px, iDrag.x);
    }
    vec4 window = winAt(px);
    int kind = drag ? kCovers : kindOf();
    t = clamp(kind == kLeaves ? 1.0 - t : t, 0.0, 1.0);
    if (t >= 1.0 && !drag) {
        return kind == kLeaves ? vec4(0.0) : window;
    }
    bool framed = inFrame(px);
    if (kind == kAppears) {
        return slams(px, t, vec4(0.0));
    }
    findChange(kind);
    if (gGrows) {
        return slams(px, t, oldWinAt(px));
    }
    bool shrinks = gShrinks;
    int covers = pieceCount(kind);
    findParts(kind, covers);
    int shown = 0; // pieces that can be seen
    // The way of the beam, in pixels of cutting. It goes from one side to the other, one
    // piece at a time, and into each piece from the nearer end. It goes faster between them.
    float begins[4] = float[4](0.0, 0.0, 0.0, 0.0);
    float ends[4] = float[4](0.0, 0.0, 0.0, 0.0);
    bool back[4] = bool[4](false, false, false, false);
    vec2 came[4] = vec2[4](vec2(0.0), vec2(0.0), vec2(0.0), vec2(0.0)); // the end of the cut before
    float path = 0.0;
    float deepest = 0.0;
    float dir = pick(21.0) < 0.5 ? 1.0 : -1.0;
    vec2 last = vec2(0.0);
    for (int k = 0; k < covers; ++k) {
        int i = 0;
        for (int a = 0; a < covers; ++a) { // the piece with k others before it
            vec4 ra = gPart[a];
            int before = 0;
            for (int b = 0; b < covers; ++b) {
                vec4 rb = gPart[b];
                float d = dir * (rb.x + rb.z - ra.x - ra.z);
                before += d < 0.0 || (d == 0.0 && b < a) ? 1 : 0;
            }
            i = before == k ? a : i;
        }
        begins[i] = path;
        ends[i] = path;
        if (gMode[i] == kGone) {
            continue;
        }
        vec4 cuts[4];
        vec4 part;
        bool halves;
        int n = beamCuts(kind, i, false, cuts, part, halves);
        vec2 first = cuts[0].xy;
        vec2 final = cuts[n - 1].zw;
        if (shown++ > 0) {
            back[i] = length(final - last) < length(first - last);
            path += length((back[i] ? final : first) - last) / 2.5;
        }
        came[i] = last;
        begins[i] = path;
        path += cutLength(cuts, n);
        ends[i] = path;
        last = back[i] ? first : final;
        deepest = max(deepest, iResolution.y - part.y);
    }
    // The window slams in, and the beam starts while it comes down. If nobody could see that,
    // the beam starts at once.
    bool lands = kind == kUnders && landsOnDesktop();
    float landing = lands ? 0.09 : 0.0;
    float cutting = clamp(path / kBeam, 0.11, 0.42 + 0.14 * float(shown - 1));
    float falling = clamp(1.12 * sqrt(2.0 * deepest / kGravity), 0.34, 0.80);
    float need = max(landing + cutting + falling, lands ? 0.62 : 0.0);
    need = shrinks ? max(need, cutting + kFly + 0.34) : need;
    if (drag) { // the window comes up when the pieces are gone
        float leg = iLegSeconds > 0.0 ? iLegSeconds : 1.0;
        float held = iDrag.x - max(kEnd * leg / max(leg * max(p_speed, 0.1) / need, 1.0) - iDragBegan, 0.0);
        if (held > 0.0 || iDrag.y >= 0.0) {
            return dragged(px, max(held, 0.0));
        }
    }
    t = played(t, need);
    if (t >= 1.0) {
        return kind == kLeaves ? vec4(0.0) : window;
    }
    gStart = landing / need;
    gHit = kFly / need;
    gCut = (landing + cutting) / need;
    float all = gCut - gStart;
    float drop = clamp((t - gCut) / (kEnd - gCut), 0.0, 1.0); // of the last piece
    float late = 1.0 - smoothstep(0.82, 1.0, t); // everything extra is gone at the end
    bool open = kind == kCovers && wasVisible(px);
    vec2 finger = beamFrom();

    // This window. Its shadow on the covering windows comes in late.
    vec4 c = framed || open ? window : window * smoothstep(0.70, 1.0, t);
    if (kind == kLeaves) { // its shadow goes as it falls
        c = framed ? vec4(0.0) : window * (1.0 - smoothstep(0.0, 0.12, drop));
    } else if (shrinks) { // it comes later, in front of the pieces
        c = vec4(0.0);
    } else if (kind == kResizes && !framed) { // and so does that of the old one
        c = over(c, oldWinAt(px) * (1.0 - smoothstep(0.0, 0.12, drop)));
    }
    vec3 light = vec3(0.0);
    if (kind == kUnders) {
        bool behind = false;
        for (int j = 0; j < covers; ++j) {
            behind = behind || outOf(px, iUnderRects[j]) < 0.0;
        }
        float shade = behind && !framed ? smoothstep(0.70, 1.0, t) : 1.0; // on the other windows
        if (lands) {
            c = slam(px, min(t / gHit, 1.0), max(t - gHit, 0.0) * need / kSlam, light) * shade;
            light *= behind ? 0.0 : 1.0;
        } else { // a last edge with no window in the way comes in softly as the beam starts
            c = window * shade * (behind ? 1.0 : smoothstep(0.0, 0.12 / need, t));
        }
    }

    for (int i = covers - 1; i >= 0; --i) {
        // The last bits beside a window in front, too thin for a piece, go when that one falls.
        if (framed && (kind == kCovers || kind == kUnders) && outOf(px, pieceRect(kind, i)) < 0.0
            && (gMode[i] == kGone || outOf(px, gPart[i]) >= 0.0)) {
            bool front = false;
            for (int j = 0; j < i; ++j) {
                front = front || outOf(px, pieceRect(kind, j)) < 0.0;
            }
            if (!front) {
                float hold = 1.0 - smoothstep(0.0, 0.05, t - gStart - all * ends[gBy[i]] / path);
                vec4 bit = pieceAt(kind, px) * hold;
                c = hasPicture() ? over(bit, c) : mix(c, vec4(0.0), hold);
            }
        }
        if (gMode[i] == kGone) {
            continue;
        }
        vec4 cuts[4];
        vec4 part;
        bool halves;
        int n = beamCuts(kind, i, back[i], cuts, part, halves);
        float len = cutLength(cuts, n);
        // The times of this piece. It falls as long as the others, only sooner.
        float from0 = gStart + all * begins[i] / path;
        float cutAt = gStart + all * ends[i] / path;
        float spent = max(cutAt - from0, 1.0e-4);
        float done = clamp((t - from0) / spent, 0.0, 1.0);
        float drop = clamp((t - cutAt) / (kEnd - gCut), 0.0, 1.0);
        vec2 size = max(part.zw - part.xy, vec2(1.0));
        vec2 mid = 0.5 * (part.xy + part.zw);

        vec2 near = nearCut(cuts, n, px);
        float hidden = 0.0; // behind a falling piece

        // The pieces.
        bool strips = gMode[i] != kOne;
        bool tall = halves && (strips ? gMode[i] == kSides : upright(part, i)); // a right half and a left one
        vec4 split = !strips ? (halves ? slice(part, i) : cuts[0]) : (gMode[i] == kSides ? vec4(gGap[i].x, part.y, gGap[i].x, part.w) : vec4(part.x, gGap[i].y, part.z, gGap[i].y));
        vec2 along = normalize(split.zw - split.xy);
        for (int h = 0; h < (halves ? 2 : 1); ++h) {
            float side = h == 0 ? 1.0 : -1.0;
            int way = int(floor(4.0 * pick(float(i) * 5.0 + 11.0)));
            way = strips && way < 3 ? (way == 1 ? 0 : way == 2 ? 3 : way) : way; // a strip tips or spins
            // The place of this piece, and what it turns around.
            vec4 own = part;
            if (strips) {
                vec4 g = gGap[i];
                own = gMode[i] == kSides ? (h == 0 ? vec4(g.z, part.yzw) : vec4(part.xy, g.x, part.w))
                                         : (h == 0 ? vec4(part.x, g.w, part.zw) : vec4(part.xyz, g.y));
                size = max(own.zw - own.xy, vec2(1.0));
                mid = 0.5 * (own.xy + own.zw);
            } else if (tall) {
                own.x = h == 0 ? min(split.x, split.z) : own.x;
                own.z = h == 0 ? own.z : max(split.x, split.z);
                size = max(own.zw - own.xy, vec2(1.0));
                mid = 0.5 * (own.xy + own.zw);
                // It spins, or leans away from the other half, or one hangs on below.
                way = way == 2 || (way == 1 && cuts[n - 1].w < mid.y) ? 0 : way;
            }
            float wait = h == 0 ? (way == 2 ? 0.16 : 0.0) : (way == 2 ? 0.0 : (way == 1 ? 0.22 : 0.12));
            float go = clamp((drop - wait) / (1.0 - wait), 0.0, 1.0);
            float toFloor = iResolution.y - part.y + 0.25 * size.x + 10.0; // room for the turn
            // A lone piece hangs or spins. Of two halves, the lower one hangs, and the other tips.
            float loose = halves ? (pick(float(i) * 5.0 + 12.0) < 0.5 ? -1.0 : 1.0) : (mid.x >= 0.5 * (frameLo().x + frameHi().x) ? 1.0 : -1.0);
            loose = tall && !strips && way != 3 ? 1.0 : loose;
            vec3 pose = fallOf(halves && h == 1 && way == 1 ? 0 : way, go, halves ? side : 0.0, mid, size, cuts[n - 1], loose, toFloor);
            if (tall && !strips && (way != 1 || h == 1)) { // around the foot, so that they part at the top
                pose.y += side * 0.5 * size.y * abs(sin(pose.x));
            }
            if (own.y + pose.z - 0.25 * size.x > iResolution.y) {
                continue; // it is off the screen
            }
            // The space between this piece, turned as it is, and the window it was cut from.
            vec4 whole = pieceRect(kind, i);
            if (halves && !strips && !tall) {
                own.y = h == 0 ? min(split.y, split.w) : own.y;
                own.w = h == 0 ? own.w : max(split.y, split.w);
            }
            vec2 reach = 0.5 * (own.zw - own.xy);
            vec2 wide = vec2(abs(cos(pose.x)) * reach.x + abs(sin(pose.x)) * reach.y, abs(sin(pose.x)) * reach.x + abs(cos(pose.x)) * reach.y);
            vec2 now = mid + pose.yz + turned(pose.x) * (0.5 * (own.xy + own.zw) - mid);
            vec2 apart = max(whole.xy - now - wide, now - wide - whole.zw);
            float clear = max(apart.x, apart.y);
            // It is burned before it reaches the bottom of the screen, if there is room for that.
            float burn = clamp(clear / max(0.8 * (iResolution.y - whole.w), 160.0), 0.0, 1.0);
            vec2 from = mid + transpose(turned(pose.x)) * (px - mid - pose.yz);
            float off = outOf(from, part);
            if (halves) {
                off = max(off, side * dot(from - split.xy, (tall ? along.y < 0.0 : along.x > 0.0) ? vec2(along.y, -along.x) : vec2(-along.y, along.x)));
            }
            if (off > 1.0) {
                continue;
            }
            bool taken = false; // this part belongs to an earlier, larger cover
            for (int j = 0; j < i; ++j) {
                taken = taken || outOf(from, pieceRect(kind, j)) < 0.0;
            }
            if (taken) {
                continue;
            }
            float mask = go > 0.0 ? smoothstep(0.7, -0.7, off) : step(off, 0.0);
            vec2 rim = nearCut(cuts, n, from);
            // What is left to burn, without the noise, which adds 0 to 0.55. Most pixels are
            // far from the fire, or gone already, and need no noise.
            float left = 0.45 * clamp(rim.x / (0.6 * min(size.x, size.y)), 0.0, 1.0) - mix(-0.08, 0.88, burn);
            if (burn > 0.0 && left + 0.55 < -0.012) {
                continue;
            }
            vec4 piece = pieceAt(kind, from);
            if (rim.x < 30.0) { // only near a cut is anything hot
                float made = done - rim.y / len;
                float heat = made > 0.0 ? exp(-(made * spent + max(t - cutAt, 0.0)) / 0.20) : 0.0;
                // The air fans the hot edge as the piece falls.
                float fanned = p_glow * smoothstep(0.0, 0.22, go);
                heat = max(heat, min(0.92 * fanned, 1.0) * (0.90 + 0.10 * simplex2D(from / 16.0 + go * 5.0)));
                float shownHeat = step(0.001, made) * p_heat;
                piece.rgb += molten(heat) * exp(-rim.x / 3.2) * shownHeat * (1.0 - fanned) * (0.35 + 0.65 * step(0.001, go)) * piece.a;
                // While it falls, the edge is a sharp line, white hot outside and orange inside.
                vec3 line = molten(heat * mix(1.0, 0.52, smoothstep(0.8, 3.4, rim.x)));
                piece.rgb = mix(piece.rgb, line * piece.a, clamp(smoothstep(4.6, 3.8, rim.x) * fanned * shownHeat, 0.0, 1.0));
            }
            if (burn > 0.0 && left < 0.045) {
                left += 0.42 * simplex2D(from / 80.0 + 3.0) + 0.13 * simplex2D(from / 21.0);
                float ember = clamp(smoothstep(0.045, 0.030, left) * p_heat * smoothstep(0.0, 0.08, burn), 0.0, 1.0);
                piece.rgb = mix(piece.rgb, molten(mix(0.95, 0.50, smoothstep(0.0, 0.035, left))) * piece.a, ember);
                mask *= smoothstep(-0.012, 0.012, left) * (1.0 - smoothstep(0.90, 1.0, burn));
            }
            hidden = max(hidden, mask * step(0.001, go));
            // A cover has round corners, and this window shows behind them. The other pieces
            // are all that is there.
            c = kind == kCovers || kind == kUnders ? (hasPicture() ? over(piece * mask, c) : mix(c, vec4(0.0), mask)) : mix(c, piece, mask);
        }

        // The cut: a dark line, and the edge that is still hot.
        float made = done - near.y / len;
        if (made > 0.0 && near.x < 60.0) {
            float heat = exp(-(made * spent + max(t - cutAt, 0.0)) / 0.22);
            bool stays = drop <= 0.0 || !(framed || shrinks); // on the cover, not on this window
            float line = smoothstep(2.2, 0.8, near.x) * (stays ? 1.0 : 0.0) * (1.0 - smoothstep(0.60, 0.85, t)) * (1.0 - hidden);
            c = over(vec4(0.0, 0.0, 0.0, 0.85 * line), c);
            float glow = exp(-near.x / 1.6) * (stays ? 1.0 : 0.25) + 0.45 * heat * exp(-near.x / 9.0);
            if (!halves || drop <= 0.0) {
                light += molten(heat) * glow * p_heat * late * smoothstep(0.0, 0.02, made) * (1.0 - hidden);
            }
        }
        // The one beam: on this piece, or on its way here from the one before.
        float leaves = gStart;
        for (int j = 0; j < covers; ++j) {
            leaves = ends[j] <= begins[i] ? max(leaves, gStart + all * ends[j] / path) : leaves;
        }
        if (t >= leaves && t < cutAt) {
            bool coming = t < from0;
            vec2 head = coming ? mix(came[i], cuts[0].xy, (t - leaves) / max(from0 - leaves, 1.0e-4)) : cutPoint(cuts, n, done * len);
            float on = smoothstep(0.0, 0.03, t - gStart) * (1.0 - smoothstep(gCut - 0.03 * all, gCut, t));
            float ray = toSegment(px, finger, head);
            light += (vec3(1.0, 0.16, 0.10) * exp(-ray / 3.2) * 0.75 + vec3(0.9, 0.7, 0.6) * exp(-ray * ray / 0.9)) * p_beam * on;
            float far = length(px - head);
            light += vec3(1.0, 0.80, 0.55) * (exp(-far / 10.0) * 1.1 + exp(-far * far / 22.0)) * p_heat * on * (coming ? 0.3 : 1.0);
        }
        // Sparks fly off the cut and fall. No spark goes farther than 260 px.
        for (int k = 0; k < 20; ++k) {
            if (near.x > 260.0 || t <= from0 || t >= cutAt + 0.17) {
                break;
            }
            float id = float(k) + 20.0 * float(i);
            float born = (float(k) + hash12(vec2(id, 4.0))) / 20.0;
            light += vec3(1.0, 0.68, 0.30) * 1.4 * p_sparks * spark(px, cutPoint(cuts, n, born * len), id, (t - from0 - born * spent) / 0.17, vec2(0.0));
        }
    }
    if (shrinks && t > gCut) { // it slams in while the pieces fall
        vec3 burst;
        vec4 w = slam(px, min((t - gCut) * need / kFly, 1.0), max((t - gCut) * need - kFly, 0.0) / kSlam, burst);
        c = over(w, c);
        light = light * (1.0 - w.a) + burst;
    }
    // Where nothing is drawn yet, the light needs alpha of its own. A host can
    // drop color without alpha.
    float solid = clamp(max(light.r, max(light.g, light.b)), 0.0, 1.0);
    return vec4(clampLight(c.rgb + light), c.a + solid * (1.0 - c.a));
}
