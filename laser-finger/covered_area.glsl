#include "covers.glsl"
#include "cover_area.glsl"
#include "cover_picture.glsl"
#include "whole_screen.glsl"
#define over overHost
#define luma lumaHost
#undef over
#undef luma
#include "old_window.glsl"
float outputPeak() { return 1.0; }
vec3 clampContent(vec3 c, float a) { return clamp(c, vec3(0.0), vec3(max(a, 0.0))); }
vec3 clampLight(vec3 c) { return clamp(c, vec3(0.0), vec3(1.0)); }
vec2 frameSize() { return max(iAnchorSize, vec2(1.0)); }
