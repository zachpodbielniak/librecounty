/* lcy-session.h - everybody in a place, and what they make of each other
 *
 * Copyright 2027 Zach Podbielniak
 * SPDX-License-Identifier: AGPL-3.0-or-later
 *
 * The session decides: who sees whom, who is hit, who goes down.  It steps at a fixed
 * rate, takes intents and orders, and reads neither keys nor the camera nor the clock,
 * so that a server can own it one day.
 */

#pragma once

#include "lcy-actor.h"
#include "lcy-keypad.h"
#include "lcy-loot.h"

G_BEGIN_DECLS

#define LCY_TYPE_SESSION (lcy_session_get_type ())

G_DECLARE_FINAL_TYPE (LcySession, lcy_session, LCY, SESSION, GObject)

/**
 * LcyMind:
 * @LCY_MIND_NONE: does what lcy_session_set_intent() says: somebody plays them
 * @LCY_MIND_LED: does what its order says, and shoots at foes when that says so
 * @LCY_MIND_INFECTED: goes for whoever it sees or hears
 *
 * What moves an actor.
 */
typedef enum
{
	LCY_MIND_NONE,
	LCY_MIND_LED,
	LCY_MIND_INFECTED
} LcyMind;

/* The most places an order can lead through */
#define LCY_ORDER_PLACES (12)

/**
 * LcyOrder:
 * @places: (array): x and z of where to go, one after the other
 * @n_places: how many of them; 0 stays
 * @pace: metres a second
 * @follow: (nullable): an actor to stay behind, when there are no places left
 * @look: (array fixed-size=3): what to look at while nobody is shot at
 * @looks: whether @look counts
 * @low: stay low
 * @ready: gun up
 * @fights: whether foes are shot at
 * @searches: kneel down and search once there
 * @points: a finger out for a keypad once there
 * @lights: their flashlight is on
 *
 * What somebody who is led has been told.
 */
typedef struct
{
	gfloat       places[LCY_ORDER_PLACES][2];
	guint        n_places;
	gfloat       pace;
	const gchar *follow;
	gfloat       look[3];
	gboolean     looks;
	gboolean     low;
	gboolean     ready;
	gboolean     fights;
	gboolean     searches;
	gboolean     points;
	gboolean     lights;
} LcyOrder;

/**
 * lcy_session_new:
 * @world: a level
 * @rules: who may hurt whom
 * @seed: of everything that is left to chance
 *
 * Returns: (transfer full): a session with nobody in it
 */
LcySession *
lcy_session_new(
	LrgWorld3D *world,
	LcyRules   *rules,
	guint32     seed
);

/**
 * lcy_session_add:
 * @self: a session
 * @name: a person of the level
 * @faction: whom they belong to
 * @mind: what moves them
 * @awake: whether an infected one is, from the beginning
 * @error: return location
 *
 * Returns: (transfer none) (nullable): the actor
 */
LcyActor *
lcy_session_add(
	LcySession   *self,
	const gchar  *name,
	const gchar  *faction,
	LcyMind       mind,
	gboolean      awake,
	GError      **error
);

/**
 * lcy_session_get_actor:
 * @self: a session
 * @name: of somebody
 *
 * Returns: (transfer none) (nullable): them
 */
LcyActor *
lcy_session_get_actor(
	LcySession  *self,
	const gchar *name
);

/**
 * lcy_session_get_n_actors:
 * @self: a session
 *
 * Returns: how many there are, those who are down as well
 */
guint
lcy_session_get_n_actors(
	LcySession *self
);

/**
 * lcy_session_get_nth:
 * @self: a session
 * @nth: 0 to lcy_session_get_n_actors() - 1
 *
 * Returns: (transfer none) (nullable): an actor
 */
LcyActor *
lcy_session_get_nth(
	LcySession *self,
	guint       nth
);

/**
 * lcy_session_count:
 * @self: a session
 * @faction: of whom
 *
 * Returns: how many of them still stand
 */
guint
lcy_session_count(
	LcySession  *self,
	const gchar *faction
);

/**
 * lcy_session_set_mind:
 * @self: a session
 * @name: of somebody
 * @mind: what moves them from now on
 *
 * Takes them over, or hands them back.
 */
void
lcy_session_set_mind(
	LcySession  *self,
	const gchar *name,
	LcyMind      mind
);

/**
 * lcy_session_set_intent:
 * @self: a session
 * @name: of somebody of %LCY_MIND_NONE
 * @intent: what they want, until it is said again
 */
void
lcy_session_set_intent(
	LcySession          *self,
	const gchar         *name,
	const LcyWalkIntent *intent
);

/**
 * lcy_session_order:
 * @self: a session
 * @name: of somebody of %LCY_MIND_LED
 * @order: what they are to do instead of what they do now
 *
 * Returns: %FALSE when nobody here is called that
 */
gboolean
lcy_session_order(
	LcySession     *self,
	const gchar    *name,
	const LcyOrder *order
);

/**
 * lcy_session_has_arrived:
 * @self: a session
 * @name: of somebody of %LCY_MIND_LED
 *
 * Returns: whether they are where their order leads
 */
gboolean
lcy_session_has_arrived(
	LcySession  *self,
	const gchar *name
);

/**
 * lcy_session_wake:
 * @self: a session
 * @name: of somebody of %LCY_MIND_INFECTED
 *
 * It has noticed something.
 *
 * Returns: %FALSE when nobody here is called that
 */
gboolean
lcy_session_wake(
	LcySession  *self,
	const gchar *name
);

/**
 * lcy_session_is_awake:
 * @self: a session
 * @nth: as of lcy_session_get_nth()
 *
 * Returns: whether that is an infected one that is up and after somebody
 */
gboolean
lcy_session_is_awake(
	LcySession *self,
	guint       nth
);

/**
 * lcy_session_set_deaf:
 * @self: a session
 * @name: of somebody of %LCY_MIND_INFECTED
 * @deaf: whether noise does not wake them
 *
 * For one that has to wait until lcy_session_wake(): shut in somewhere, or a later wave.
 * A hit wakes it all the same.
 */
void
lcy_session_set_deaf(
	LcySession  *self,
	const gchar *name,
	gboolean     deaf
);

/**
 * lcy_session_make_noise:
 * @self: a session
 * @at: (array fixed-size=3): where
 * @reach: metres it is heard over
 *
 * Something is heard: a shot, a siren, a car door.  The infected near it wake up and go
 * there.
 */
void
lcy_session_make_noise(
	LcySession   *self,
	const gfloat *at,
	gfloat        reach
);

/**
 * lcy_session_get_loot:
 * @self: a session
 *
 * Returns: (transfer none): what there is to find, and who has found what
 */
LcyLoot *
lcy_session_get_loot(
	LcySession *self
);

/**
 * lcy_session_add_keypad:
 * @self: a session
 * @name: what it is called
 * @at: (array fixed-size=3): its middle
 * @yaw: radians its front is turned to the left of +x
 * @code: (nullable): its four digits; %NULL draws some, others in every game
 *
 * Returns: (transfer none) (nullable): it, or %NULL when @code is none
 */
LcyKeypad *
lcy_session_add_keypad(
	LcySession   *self,
	const gchar  *name,
	const gfloat *at,
	gfloat        yaw,
	const gchar  *code
);

/**
 * lcy_session_get_keypad:
 * @self: a session
 * @name: of a keypad
 *
 * Returns: (transfer none) (nullable): it
 */
LcyKeypad *
lcy_session_get_keypad(
	LcySession  *self,
	const gchar *name
);

/**
 * lcy_session_find_keypad:
 * @self: a session
 * @at: (array fixed-size=3): where somebody stands
 *
 * Returns: (transfer none) (nullable): the name of a keypad an arm reaches from there
 */
const gchar *
lcy_session_find_keypad(
	LcySession   *self,
	const gfloat *at
);

/**
 * lcy_session_type:
 * @self: a session
 * @who: somebody who stands before it
 * @keypad: name of a keypad
 * @keys: (nullable): what they press, key by key; %NULL for the right code
 *
 * A finger goes from key to key.  Each that it presses is told by the signal
 * #LcySession::key-pressed.
 *
 * Returns: %FALSE when one of them is not here
 */
gboolean
lcy_session_type(
	LcySession  *self,
	const gchar *who,
	const gchar *keypad,
	const gchar *keys
);

/**
 * lcy_session_step:
 * @self: a session
 * @delta: seconds; always the same
 *
 * Everybody decides and moves.  Call it before the step of the level.
 */
void
lcy_session_step(
	LcySession *self,
	gfloat      delta
);

G_END_DECLS
