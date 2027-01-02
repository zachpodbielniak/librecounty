/* lcy-actor.h - somebody on their feet
 *
 * Copyright 2027 Zach Podbielniak
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#pragma once

#include "lcy-intent.h"
#include "lcy-rules.h"

G_BEGIN_DECLS

#define LCY_TYPE_ACTOR (lcy_actor_get_type ())

G_DECLARE_FINAL_TYPE (LcyActor, lcy_actor, LCY, ACTOR, GObject)

/**
 * lcy_actor_new:
 * @world: a level
 * @name: an entity of it with a `person3d`; a `shooter3d` beside it gives them a gun, and
 *   an entity of that name with "Light" behind it is their flashlight
 * @faction: whom they belong to
 * @player: whether a person plays them
 * @error: return location
 *
 * Takes over a person of a level.
 *
 * Returns: (transfer full) (nullable): the actor
 */
LcyActor *
lcy_actor_new(
	LrgWorld3D   *world,
	const gchar  *name,
	const gchar  *faction,
	gboolean      player,
	GError      **error
);

/**
 * lcy_actor_step:
 * @self: an actor
 * @intent: what they want
 * @delta: seconds of this step
 *
 * Walks, turns, aims and shoots as far as their body can, before a step of the level.
 */
void
lcy_actor_step(
	LcyActor            *self,
	const LcyWalkIntent *intent,
	gfloat               delta
);

/**
 * lcy_actor_get_name:
 * @self: an actor
 *
 * Returns: (transfer none): the name of their entity
 */
const gchar *
lcy_actor_get_name(
	LcyActor *self
);

/**
 * lcy_actor_get_side:
 * @self: an actor
 *
 * Returns: (transfer none): whom they belong to, for #LcyRules
 */
const LcySide *
lcy_actor_get_side(
	LcyActor *self
);

/**
 * lcy_actor_get_entity:
 * @self: an actor
 *
 * Returns: (transfer none): their entity
 */
LrgEntity3D *
lcy_actor_get_entity(
	LcyActor *self
);

/**
 * lcy_actor_get_gun:
 * @self: an actor
 *
 * Returns: (transfer none) (nullable): what they hold
 */
LrgFirearmComponent *
lcy_actor_get_gun(
	LcyActor *self
);

/**
 * lcy_actor_get_position:
 * @self: an actor
 * @out: (out caller-allocates) (array fixed-size=3): where their feet are
 */
void
lcy_actor_get_position(
	LcyActor *self,
	gfloat   *out
);

/**
 * lcy_actor_place:
 * @self: an actor
 * @at: (array fixed-size=3): where their feet are to be
 * @yaw: radians they are turned to the left of +x
 *
 * Puts them somewhere else at once.
 */
void
lcy_actor_place(
	LcyActor     *self,
	const gfloat *at,
	gfloat        yaw
);

/**
 * lcy_actor_get_eye:
 * @self: an actor
 * @out: (out caller-allocates) (array fixed-size=3): where their eyes are
 */
void
lcy_actor_get_eye(
	LcyActor *self,
	gfloat   *out
);

/**
 * lcy_actor_get_yaw:
 * @self: an actor
 *
 * Returns: radians they are turned to the left of +x
 */
gfloat
lcy_actor_get_yaw(
	LcyActor *self
);

/**
 * lcy_actor_get_speed:
 * @self: an actor
 *
 * Returns: how fast they go, in metres a second
 */
gfloat
lcy_actor_get_speed(
	LcyActor *self
);

/**
 * lcy_actor_is_blocked:
 * @self: an actor
 *
 * Returns: whether something was in their way in the last step
 */
gboolean
lcy_actor_is_blocked(
	LcyActor *self
);

/**
 * LcyRideManner:
 * @LCY_RIDE_CALMLY: by the door, and that is shut afterwards
 * @LCY_RIDE_HURRIES: the same, but who gets out leaves it open
 * @LCY_RIDE_AT_ONCE: they have sat there all the time
 *
 * How somebody gets in or out of a car.
 */
typedef enum
{
	LCY_RIDE_CALMLY,
	LCY_RIDE_HURRIES,
	LCY_RIDE_AT_ONCE
} LcyRideManner;

/**
 * lcy_actor_ride:
 * @self: an actor
 * @car: (nullable): a vehicle; %NULL to get out
 * @seat: (nullable): an entity below it to sit on, %NULL to drive it
 * @manner: how
 *
 * Gets in: walks to the door of that side, opens it, sits down and shuts it.  Or gets out the
 * same way.  Who rides goes where the car goes, with the gun on the back.
 */
void
lcy_actor_ride(
	LcyActor    *self,
	LrgEntity3D  *car,
	const gchar  *seat,
	LcyRideManner manner
);

/**
 * lcy_actor_is_seated:
 * @self: an actor
 *
 * Returns: whether they sit in a car with its door shut, and not on their way in or out
 */
gboolean
lcy_actor_is_seated(
	LcyActor *self
);

/**
 * lcy_actor_get_car:
 * @self: an actor
 *
 * Returns: (transfer none) (nullable): what they ride in
 */
LrgEntity3D *
lcy_actor_get_car(
	LcyActor *self
);

/**
 * lcy_actor_touch:
 * @self: an actor
 * @at: (nullable) (array fixed-size=3): where the tip of their right index finger is to
 *   be, %NULL to let the arm down
 *
 * Stretches out an arm.  The fingertip follows when this is said again with another place.
 */
void
lcy_actor_touch(
	LcyActor     *self,
	const gfloat *at
);

/**
 * lcy_actor_hurt:
 * @self: an actor
 * @amount: of 100
 * @reels: whether it throws them off their feet for a moment
 *
 * Takes health from them.  Whether it may be taken is for lcy_rules_may_hurt() to say,
 * and for #LcySession to ask.
 */
void
lcy_actor_hurt(
	LcyActor *self,
	gfloat    amount,
	gboolean  reels
);

/**
 * lcy_actor_set_toughness:
 * @self: an actor
 * @toughness: what health is divided into; 1 is that of a person, 0 cannot be hurt
 */
void
lcy_actor_set_toughness(
	LcyActor *self,
	gfloat    toughness
);

/**
 * lcy_actor_get_health:
 * @self: an actor
 *
 * Returns: 0 to 100
 */
gfloat
lcy_actor_get_health(
	LcyActor *self
);

/**
 * lcy_actor_is_down:
 * @self: an actor
 *
 * Returns: whether they will not get up again
 */
gboolean
lcy_actor_is_down(
	LcyActor *self
);

/**
 * lcy_actor_is_searching:
 * @self: an actor
 *
 * Returns: whether they are down on a knee with their hands in something
 */
gboolean
lcy_actor_is_searching(
	LcyActor *self
);

/**
 * lcy_actor_can_grab:
 * @self: an actor
 *
 * Returns: whether their hands are free to take hold of somebody
 */
gboolean
lcy_actor_can_grab(
	LcyActor *self
);

/**
 * lcy_actor_take_bite:
 * @self: an actor
 *
 * Returns: %TRUE once for each grab, in the moment its teeth close
 */
gboolean
lcy_actor_take_bite(
	LcyActor *self
);

G_END_DECLS
