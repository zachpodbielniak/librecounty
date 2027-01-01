/* lcy-player.h - somebody at the keys
 *
 * Copyright 2027 Zach Podbielniak
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#pragma once

#include "lcy-chapter.h"

G_BEGIN_DECLS

#define LCY_TYPE_PLAYER (lcy_player_get_type ())

G_DECLARE_FINAL_TYPE (LcyPlayer, lcy_player, LCY, PLAYER, GObject)

/**
 * LcyKeys:
 * @right: -1 to 1: to the left or to the right
 * @ahead: -1 to 1: back or ahead
 * @turn: degrees the view is turned to the right in this step
 * @tilt: degrees it is turned up
 * @aim: whether the gun is held up
 * @fire: whether the trigger is held
 * @run: whether they hurry; in a car, the low range
 * @low: whether they keep low; in a car, the hand brake
 * @use: whether the key to use something went down in this step
 * @lamp: whether the key for the lamps did
 * @winch: whether the key for the winch did
 * @glasses: whether binoculars are held up
 * @digit: a digit that went down, '*', or 0
 *
 * What is held and pressed.  Where it comes from does not matter: a keyboard, a test.
 */
typedef struct
{
	gfloat   right;
	gfloat   ahead;
	gfloat   turn;
	gfloat   tilt;
	gboolean aim;
	gboolean fire;
	gboolean run;
	gboolean low;
	gboolean use;
	gboolean lamp;
	gboolean winch;
	gboolean glasses;
	gchar    digit;
} LcyKeys;

/**
 * lcy_player_new:
 * @stage: a level with its people
 * @chapter: what happens there
 * @who: (nullable): whom they play; %NULL for one who only drives
 * @car: (nullable): the car that is theirs
 *
 * Takes over somebody of a chapter.
 *
 * Returns: (transfer full): the player
 */
LcyPlayer *
lcy_player_new(
	LcyStage    *stage,
	LcyChapter  *chapter,
	const gchar *who,
	const gchar *car
);

/**
 * lcy_player_get_winch:
 * @self: a player
 *
 * The winch of their car, which is there once it was hooked on for the first time.
 *
 * Returns: (transfer none) (nullable): it
 */
LrgVehicleWinchComponent *
lcy_player_get_winch(
	LcyPlayer *self
);

/**
 * lcy_player_step:
 * @self: a player
 * @keys: what is pressed
 * @delta: seconds of this step
 *
 * Turns keys into what somebody wants.  Call it before lcy_stage_step().
 */
void
lcy_player_step(
	LcyPlayer     *self,
	const LcyKeys *keys,
	gfloat         delta
);

/**
 * lcy_player_look:
 * @self: a player
 * @view: (out caller-allocates): what they see
 *
 * Over the shoulder on foot, behind the car in one.
 */
void
lcy_player_look(
	LcyPlayer *self,
	LcyView   *view
);

/**
 * lcy_player_get_hint:
 * @self: a player
 *
 * Returns: (transfer none) (nullable): what the key to use something would do here
 */
const gchar *
lcy_player_get_hint(
	LcyPlayer *self
);

/**
 * lcy_player_is_driving:
 * @self: a player
 *
 * Returns: whether they sit at a wheel
 */
gboolean
lcy_player_is_driving(
	LcyPlayer *self
);

/**
 * lcy_player_has_glasses_up:
 * @self: a player
 *
 * Returns: whether they look through binoculars
 */
gboolean
lcy_player_has_glasses_up(
	LcyPlayer *self
);

G_END_DECLS
