#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# fold-content-per-event: the snapshot from before a resize depends on the pack that the window
# plays on that event, and not on the pack of the last animation. Runner: 1 output, no flags.
# Staging: two floating windows. A rule gives c1 Stretch on placeIn, which samples the old
#   content, and window-morph on placeOut, which does not. A rule gives c2 no pack on both.
#   Each press is KWin's own setMaximize.
# Asserts: after a restore of c1, and after a maximize and a restore of c2, the maximize of c1
#   takes the old content from before the resize. The restore of c1 and both changes of c2
#   capture nothing. When c1 is stopped and does not answer a maximize, its snapshot is released.
# A FAIL means: one value for the whole effect decides (workspace#316), or a snapshot stays.
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
kwjs_ok
setmax() { on "$1" "w[i].setMaximize($2, $2);"; }
captured() { elog "Captured the old content of [^ ]*$1" | wc -l; }
source_of() { elog "Old content of [^ ]*$1" | tail -1 | grep -oE "first paint|before the resize"; }
packs() { # CAPTION PLACE-IN PLACE-OUT
    local rid
    rid=$(rule_add '{"actions":[{"event":"window.movement.placeIn","effectId":"'"$2"'","type":"overrideAnimationShader"},{"event":"window.movement.placeOut","effectId":"'"$3"'","type":"overrideAnimationShader"}],"enabled":true,"match":{"all":[{"field":"title","op":"equals","value":"'"$1"'"}]},"name":"probe old content '"$1"'","priority":50}') \
        || stage_fail "rules.save refused the rule for $1"
    on_exit "rule_remove '$rid'"
}
# press CAPTION true|false: one maximize or restore, with the lines of it since emark
press() {
    emark
    setmax "$1" "$2"
    sleep 2
    [ "$(maxof "$(geo "$1")")" = "$([ "$2" = true ] && echo 3 || echo 0)" ] || stage_fail "$1 did not take maximize=$2 ($(geo "$1"))"
}
open c1 500 350
open c2 500 350
ids
C1=$(uuid c1)
C2=$(uuid c2)
[ -n "$C1" ] && [ -n "$C2" ] || stage_fail "c1 or c2 never mapped"
packs c1 stretch window-morph
packs c2 "" ""
sleep 1.5

# The first use of a pack can capture for nothing: what it samples is known after it compiles.
press c1 true
[ -n "$(source_of "$C1")" ] || stage_fail "the maximize of c1 did not play Stretch"
press c1 false
press c1 true
press c1 false
check "restore of c1 (window-morph): captures" "$(captured "$C1")" -eq 0
press c1 true
check "maximize of c1 after its restore: old content" "$(source_of "$C1")" = "before the resize"
press c1 false
press c2 true
check "maximize of c2 (no pack): captures" "$(captured "$C2")" -eq 0
press c2 false
check "restore of c2 (no pack): captures" "$(captured "$C2")" -eq 0
press c1 true
check "maximize of c1 after c2: old content" "$(source_of "$C1")" = "before the resize"
press c1 false

emark
cstop c1
setmax c1 true
sleep 5
[ "$(captured "$C1")" -eq 1 ] || stage_fail "no capture for the maximize that c1 does not answer"
check "snapshot of a maximize that c1 does not answer: released" \
    "$(elog "Released unused old content of windows: 1" | wc -l)" -eq 1
finish
