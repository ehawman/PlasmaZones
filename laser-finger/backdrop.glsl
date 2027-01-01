// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
//
// The picture of what is behind the window, under the names that the version for a newer
// PlasmaZones uses. Without a picture, the real screen shows through.
#include "cover_picture.glsl"

#ifdef PHOSPHOR_DECLARE_COVER_PICTURE
#define iHasBackdrop iHasCoverPicture
#else
#define iHasBackdrop 0
#endif

vec4 backdropAt(vec2 px) { return inFrame(px) ? coverAt(px) : vec4(0.0); }
