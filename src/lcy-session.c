/* lcy-session.c - everybody in a place, and what they make of each other
 *
 * Copyright 2027 Zach Podbielniak
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "lcy-session.h"

#include <math.h>
#include <string.h>

/* metres between two places of a trail, and how many of them are remembered */
#define TRAIL_EVERY  (0.5f)
#define TRAIL_PLACES (160)
/* seconds between two looks for a foe: eyes are not free, and nobody is that quick */
#define LOOKS        (0.20f)
#define ARMS         (1.15f)
#define SHOT_REACH   (70.0f)

/* seconds from one key to the next, and when of them the finger is down */
#define KEY_TAKES  (0.46f)
#define KEY_DOWN   (0.30f)
#define KEY_UP     (0.38f)
/* metres a finger is held before the keys */
#define KEY_HOVERS (0.030f)

/* A keypad, and who types on it. */
typedef struct
{
	gchar     *name;
	LcyKeypad *lock;
	gfloat     at[3];
	gfloat     yaw;
	gint       typist;
	gchar     *keys;
	guint      next;
	gfloat     time;
} Pad;

typedef struct
{
	LcyActor      *actor;
	LcyMind        mind;
	LcyWalkIntent  intent;
	LcyOrder       order;
	gchar         *follow;
	guint          leg;

	/* what they know */
	gboolean       awake;
	gboolean       deaf;
	gint           foe;
	gboolean       sees;
	gfloat         looks_in;
	gfloat         heard[3];
	gboolean       hears;
	gfloat         waits;

	/* how they shoot: a burst, and a pause after it */
	gfloat         burst;
	gfloat         pause;
	gfloat         on_target;
	gfloat         miss[3];
	gfloat         since_shot;

	/* how fast this one runs */
	gfloat         runs;
	/* past what stands in the way: seconds left, and to which side */
	gfloat         sidles;
	gfloat         side;
	gfloat         same_wall;
	gfloat         stuck;

	/* where they came along, for whoever goes after them */
	gfloat         trail[TRAIL_PLACES][3];
	guint          n_trail;
	gulong         fired;
	gulong         hit;
} Member;

/* What signals of a member bring along. */
typedef struct
{
	LcySession *session;
	guint       index;
} Hook;

struct _LcySession
{
	GObject parent_instance;

	LrgWorld3D *world;
	LcyRules   *rules;
	GRand      *chance;
	GPtrArray  *members;
	LcyLoot    *loot;
	GArray     *pads;
	guint32     seed;
};

enum
{
	SIGNAL_KEY_PRESSED,
	N_SIGNALS
};

static guint signals[N_SIGNALS];

G_DEFINE_TYPE (LcySession, lcy_session, G_TYPE_OBJECT)

static Member *
nth(
	LcySession *self,
	guint       index
){
	return (Member *)g_ptr_array_index (self->members, index);
}

static LrgComponent *
find_wounds(
	Member *member
){
	return lrg_entity3d_get_component (lcy_actor_get_entity (member->actor), LRG_TYPE_WOUND_COMPONENT);
}

static void
member_free(
	gpointer data
){
	Member *member = (Member *)data;

	LrgFirearmComponent *gun = lcy_actor_get_gun (member->actor);
	LrgComponent        *wounds = find_wounds (member);

	if (gun != NULL && member->fired != 0 && g_signal_handler_is_connected (gun, member->fired))
		g_signal_handler_disconnect (gun, member->fired);
	if (wounds != NULL && member->hit != 0 && g_signal_handler_is_connected (wounds, member->hit))
		g_signal_handler_disconnect (wounds, member->hit);
	g_clear_object (&member->actor);
	g_free (member->follow);
	g_free (member);
}

static void
pad_clear(
	gpointer data
){
	Pad *pad = (Pad *)data;

	g_free (pad->name);
	g_free (pad->keys);
	g_clear_object (&pad->lock);
}

static void
lcy_session_finalize(
	GObject *object
){
	LcySession *self = LCY_SESSION (object);

	g_clear_pointer (&self->members, g_ptr_array_unref);
	g_clear_pointer (&self->chance, g_rand_free);
	g_clear_object (&self->loot);
	g_clear_pointer (&self->pads, g_array_unref);
	g_clear_object (&self->rules);
	g_clear_object (&self->world);
	G_OBJECT_CLASS (lcy_session_parent_class)->finalize (object);
}

static void
lcy_session_class_init(
	LcySessionClass *klass
){
	G_OBJECT_CLASS (klass)->finalize = lcy_session_finalize;
	/**
	 * LcySession::key-pressed:
	 * @self: a session
	 * @keypad: name of the keypad
	 * @answer: an #LcyKeypadAnswer
	 *
	 * A key went down.
	 */
	signals[SIGNAL_KEY_PRESSED] = g_signal_new ("key-pressed", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST, 0, NULL, NULL, NULL, G_TYPE_NONE, 2, G_TYPE_STRING, G_TYPE_INT);
}

static void
lcy_session_init(
	LcySession *self
){
	self->members = g_ptr_array_new_with_free_func (member_free);
	self->loot = lcy_loot_new ();
	self->pads = g_array_new (FALSE, TRUE, sizeof (Pad));
	g_array_set_clear_func (self->pads, pad_clear);
}

LcySession *
lcy_session_new(
	LrgWorld3D *world,
	LcyRules   *rules,
	guint32     seed
){
	LcySession *self;

	g_return_val_if_fail (LRG_IS_WORLD3D (world), NULL);
	g_return_val_if_fail (LCY_IS_RULES (rules), NULL);

	self = (LcySession *)g_object_new (LCY_TYPE_SESSION, NULL);
	self->world = (LrgWorld3D *)g_object_ref (world);
	self->rules = (LcyRules *)g_object_ref (rules);
	self->chance = g_rand_new_with_seed (seed);
	self->seed = seed;
	return self;
}

static gint
find(
	LcySession  *self,
	const gchar *name
){
	guint i;

	for (i = 0; name != NULL && i < self->members->len; i++)
		if (g_strcmp0 (lcy_actor_get_name (nth (self, i)->actor), name) == 0)
			return (gint)i;
	return -1;
}

static gboolean
is_foe(
	LcySession *self,
	Member     *who,
	Member     *whom
){
	const LcySide *a = lcy_actor_get_side (who->actor);
	const LcySide *b = lcy_actor_get_side (whom->actor);

	return lcy_rules_get_relation (self->rules, a->faction, b->faction) == LCY_RELATION_HOSTILE && lcy_rules_may_hurt (self->rules, a, b);
}

/* A shot has left the barrel: it is heard far away. */
static void
on_fired(
	LrgFirearmComponent *gun,
	gdouble              speed,
	gdouble              time,
	gpointer             user_data
){
	Hook   *hook = (Hook *)user_data;
	Member *member = nth (hook->session, hook->index);
	gfloat  at[3];

	(void)gun;
	(void)speed;
	(void)time;
	member->since_shot = 0.0f;
	lcy_actor_get_position (member->actor, at);
	lcy_session_make_noise (hook->session, at, SHOT_REACH);
}

/* Who that bullet came from: of those who shot just now the one who aims closest past there. */
static gint
find_shooter(
	LcySession   *self,
	guint         whom,
	const gfloat *at
){
	gfloat best = 0.35f;
	gint   found = -1;
	guint  i;

	for (i = 0; i < self->members->len; i++)
	{
		Member *member = nth (self, i);
		gfloat  eye[3];
		gfloat  off;

		if (i == whom || member->since_shot > 1.0f || lcy_actor_get_gun (member->actor) == NULL)
			continue;
		lcy_actor_get_eye (member->actor, eye);
		off = fabsf (remainderf (atan2f (-(at[2] - eye[2]), at[0] - eye[0]) - lcy_actor_get_yaw (member->actor), 2.0f * (gfloat)G_PI));
		if (off < best)
		{
			best = off;
			found = (gint)i;
		}
	}
	return found;
}

/* What a hit takes of 100, by where it went in. */
static gfloat
weigh(
	const LrgWoundTrack *track
){
	const gfloat force = CLAMP ((gfloat)(track->energy_body / 600.0), 0.15f, 1.6f);

	if (g_str_has_prefix (track->region, "head") || g_str_has_prefix (track->region, "neck"))
		return 130.0f * MAX (force, 0.8f);
	if (g_str_has_prefix (track->region, "chest") || g_str_has_prefix (track->region, "belly") || g_str_has_prefix (track->region, "hip"))
		return 42.0f * force;
	return 20.0f * force;
}

static void
on_hit(
	LrgWoundComponent   *wounds,
	const LrgWoundTrack *track,
	guint                seed,
	gpointer             user_data
){
	Hook         *hook = (Hook *)user_data;
	LcySession   *self = hook->session;
	Member       *whom = nth (self, hook->index);
	const LcySide nobody = { NULL, 0, FALSE };
	gint          who;

	(void)wounds;
	(void)seed;
	who = find_shooter (self, hook->index, track->entry);
	if (who >= 0 && !lcy_rules_may_hurt (self->rules, who >= 0 ? lcy_actor_get_side (nth (self, (guint)who)->actor) : &nobody, lcy_actor_get_side (whom->actor)))
		return;
	whom->awake = TRUE;
	g_debug ("%s is hit in the %s: %.0f J of %.0f m/s, by %s", lcy_actor_get_name (whom->actor), track->region, track->energy_body, track->speed_in, who >= 0 ? lcy_actor_get_name (nth (self, (guint)who)->actor) : "somebody");
	lcy_actor_hurt (whom->actor, weigh (track), track->energy_body > 150.0);
}

static void
hook_free(
	gpointer  data,
	GClosure *closure
){
	(void)closure;
	g_free (data);
}

static Hook *
hook_new(
	LcySession *self,
	guint       index
){
	Hook *hook;

	hook = g_new0 (Hook, 1);
	hook->session = self;
	hook->index = index;
	return hook;
}

LcyActor *
lcy_session_add(
	LcySession   *self,
	const gchar  *name,
	const gchar  *faction,
	LcyMind       mind,
	gboolean      awake,
	GError      **error
){
	Member              *member;
	LcyActor            *actor;
	LrgComponent        *wounds;
	const guint          index = self->members->len;

	g_return_val_if_fail (LCY_IS_SESSION (self), NULL);

	if (!lcy_rules_has_faction (self->rules, faction))
	{
		g_set_error (error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT, "%s belongs to %s, and the rules know no such faction", name, faction);
		return NULL;
	}
	actor = lcy_actor_new (self->world, name, faction, mind == LCY_MIND_NONE, error);
	if (actor == NULL)
		return NULL;
	member = g_new0 (Member, 1);
	member->actor = actor;
	member->mind = mind;
	member->awake = awake;
	member->foe = -1;
	member->since_shot = 100.0f;
	member->runs = (gfloat)g_rand_double_range (self->chance, 3.6, 4.9);
	member->looks_in = (gfloat)g_rand_double_range (self->chance, 0.0, LOOKS);
	g_ptr_array_add (self->members, member);
	wounds = find_wounds (member);
	if (wounds != NULL)
		member->hit = g_signal_connect_data (wounds, "hit", G_CALLBACK (on_hit), hook_new (self, index), hook_free, (GConnectFlags)0);
	return actor;
}

LcyActor *
lcy_session_get_actor(
	LcySession  *self,
	const gchar *name
){
	gint i;

	g_return_val_if_fail (LCY_IS_SESSION (self), NULL);

	i = find (self, name);
	return i >= 0 ? nth (self, (guint)i)->actor : NULL;
}

guint
lcy_session_get_n_actors(
	LcySession *self
){
	g_return_val_if_fail (LCY_IS_SESSION (self), 0);

	return self->members->len;
}

LcyActor *
lcy_session_get_nth(
	LcySession *self,
	guint       index
){
	g_return_val_if_fail (LCY_IS_SESSION (self), NULL);

	return index < self->members->len ? nth (self, index)->actor : NULL;
}

guint
lcy_session_count(
	LcySession  *self,
	const gchar *faction
){
	guint n = 0;
	guint i;

	g_return_val_if_fail (LCY_IS_SESSION (self), 0);

	for (i = 0; i < self->members->len; i++)
		if (!lcy_actor_is_down (nth (self, i)->actor) && g_strcmp0 (lcy_actor_get_side (nth (self, i)->actor)->faction, faction) == 0)
			n++;
	return n;
}

void
lcy_session_set_mind(
	LcySession  *self,
	const gchar *name,
	LcyMind      mind
){
	gint i;

	g_return_if_fail (LCY_IS_SESSION (self));

	i = find (self, name);
	if (i < 0)
		return;
	nth (self, (guint)i)->mind = mind;
	memset (&nth (self, (guint)i)->intent, 0, sizeof (LcyWalkIntent));
}

void
lcy_session_set_intent(
	LcySession          *self,
	const gchar         *name,
	const LcyWalkIntent *intent
){
	gint i;

	g_return_if_fail (LCY_IS_SESSION (self));

	i = find (self, name);
	if (i >= 0 && nth (self, (guint)i)->mind == LCY_MIND_NONE)
		nth (self, (guint)i)->intent = *intent;
}

gboolean
lcy_session_order(
	LcySession     *self,
	const gchar    *name,
	const LcyOrder *order
){
	Member *member;
	gint    i;

	g_return_val_if_fail (LCY_IS_SESSION (self), FALSE);

	i = find (self, name);
	if (i < 0)
		return FALSE;
	member = nth (self, (guint)i);
	member->order = *order;
	g_free (member->follow);
	member->follow = g_strdup (order->follow);
	member->order.follow = member->follow;
	member->leg = 0;
	return TRUE;
}

LcyLoot *
lcy_session_get_loot(
	LcySession *self
){
	g_return_val_if_fail (LCY_IS_SESSION (self), NULL);

	return self->loot;
}

gboolean
lcy_session_has_arrived(
	LcySession  *self,
	const gchar *name
){
	gint i;

	g_return_val_if_fail (LCY_IS_SESSION (self), FALSE);

	i = find (self, name);
	return i >= 0 && nth (self, (guint)i)->leg >= nth (self, (guint)i)->order.n_places;
}

gboolean
lcy_session_is_awake(
	LcySession *self,
	guint       index
){
	g_return_val_if_fail (LCY_IS_SESSION (self), FALSE);

	return index < self->members->len && nth (self, index)->mind == LCY_MIND_INFECTED && nth (self, index)->awake;
}

void
lcy_session_set_deaf(
	LcySession  *self,
	const gchar *name,
	gboolean     deaf
){
	gint i;

	g_return_if_fail (LCY_IS_SESSION (self));

	i = find (self, name);
	if (i >= 0)
		nth (self, (guint)i)->deaf = deaf;
}

gboolean
lcy_session_wake(
	LcySession  *self,
	const gchar *name
){
	gint i;

	g_return_val_if_fail (LCY_IS_SESSION (self), FALSE);

	i = find (self, name);
	if (i >= 0)
		nth (self, (guint)i)->awake = TRUE;
	return i >= 0;
}

void
lcy_session_make_noise(
	LcySession   *self,
	const gfloat *at,
	gfloat        reach
){
	guint i;

	g_return_if_fail (LCY_IS_SESSION (self));

	for (i = 0; i < self->members->len; i++)
	{
		Member *member = nth (self, i);
		gfloat  own[3];
		gfloat  far;

		if (member->mind != LCY_MIND_INFECTED || lcy_actor_is_down (member->actor) || (member->deaf && !member->awake))
			continue;
		lcy_actor_get_position (member->actor, own);
		far = hypotf (own[0] - at[0], own[2] - at[2]);
		if (far > reach)
			continue;
		/* who sleeps needs a moment, longer when it was far away */
		if (!member->awake)
			member->waits = 0.25f + 1.1f * far / reach + (gfloat)g_rand_double_range (self->chance, 0.0, 0.5);
		member->awake = member->hears = TRUE;
		memcpy (member->heard, at, sizeof member->heard);
	}
}

/* Whether there is nothing solid between two places. */
static gboolean
is_open(
	LcySession   *self,
	const gfloat *from,
	const gfloat *to
){
	LrgDynamicsWorld *physics;
	gfloat            way[3];
	guint             i;

	physics = lrg_world3d_get_physics (self->world);
	if (physics == NULL)
		return TRUE;
	for (i = 0; i < 3; i++)
		way[i] = to[i] - from[i];
	return !lrg_dynamics_world_raycast (physics, from, way, 0.98f, LRG_PHYSICS_LAYERS_ALL, LRG_PHYSICS_NO_BODY, NULL);
}

/* The nearest foe that is seen, or that was seen last. */
static void
look_around(
	LcySession *self,
	Member     *member
){
	const gfloat reach = member->mind == LCY_MIND_INFECTED ? 45.0f : 60.0f;
	gfloat       best = reach;
	gfloat       eye[3];
	gint         found = -1;
	guint        i;

	lcy_actor_get_eye (member->actor, eye);
	for (i = 0; i < self->members->len; i++)
	{
		Member *other = nth (self, i);
		gfloat  at[3];
		gfloat  far;

		if (other == member || lcy_actor_is_down (other->actor) || lcy_actor_get_car (other->actor) != NULL || !is_foe (self, member, other))
			continue;
		/* let sleeping ones stand: a shot would wake all the others */
		if (other->mind == LCY_MIND_INFECTED && !other->awake)
			continue;
		lcy_actor_get_position (other->actor, at);
		at[1] += 1.25f;
		far = hypotf (at[0] - eye[0], at[2] - eye[2]);
		if (far >= best || !is_open (self, eye, at))
			continue;
		best = far;
		found = (gint)i;
	}
	member->sees = found >= 0;
	if (found >= 0)
		member->foe = found;
	else if (member->foe >= 0 && lcy_actor_is_down (nth (self, (guint)member->foe)->actor))
		member->foe = -1;
}

/* Along the trail of somebody: the newest place of it that can be seen, or the last known. */
static gboolean
find_trail(
	LcySession *self,
	Member     *member,
	Member     *whom,
	gfloat     *out
){
	gfloat eye[3];
	guint  i;

	lcy_actor_get_position (member->actor, eye);
	eye[1] += 0.9f;
	for (i = 0; i < MIN (whom->n_trail, TRAIL_PLACES); i++)
	{
		const gfloat *place = whom->trail[(whom->n_trail - 1u - i) % TRAIL_PLACES];
		const gfloat  at[3] = { place[0], place[1] + 0.9f, place[2] };

		if (is_open (self, eye, at))
		{
			memcpy (out, place, 3 * sizeof (gfloat));
			return TRUE;
		}
	}
	return FALSE;
}

/* Sets out for a place.  Returns how far it is. */
static gfloat
head_for(
	LcySession    *self,
	Member        *member,
	LcyWalkIntent *intent,
	const gfloat  *to,
	gfloat         pace,
	gfloat         delta
){
	gfloat at[3];
	gfloat x;
	gfloat z;
	gfloat far;

	lcy_actor_get_position (member->actor, at);
	x = to[0] - at[0];
	z = to[2] - at[2];
	far = hypotf (x, z);
	if (far < 1e-3f)
		return 0.0f;
	/* something in the way: along it for a moment, to one side */
	member->stuck = lcy_actor_is_blocked (member->actor) && lcy_actor_get_speed (member->actor) < 0.4f * pace ? member->stuck + delta : 0.0f;
	if (member->sidles <= 0.0f && member->stuck > 0.3f && far > 0.5f)
	{
		member->stuck = 0.0f;
		/* still the same wall: on along it, and not back */
		if (member->same_wall <= 0.0f)
			member->side = g_rand_boolean (self->chance) ? 1.0f : -1.0f;
		member->sidles = 0.9f;
		member->same_wall = 2.5f;
	}
	member->same_wall -= delta;
	if (member->sidles > 0.0f)
	{
		const gfloat ahead = x;

		member->sidles -= delta;
		x = 0.15f * x - member->side * z;
		z = 0.15f * z + member->side * ahead;
	}
	intent->move[0] = pace * x / hypotf (x, z);
	intent->move[1] = pace * z / hypotf (x, z);
	return far;
}

static void
think_infected(
	LcySession    *self,
	Member        *member,
	LcyWalkIntent *intent,
	gfloat         delta
){
	Member *foe;
	gfloat  at[3];
	gfloat  to[3];
	gfloat  far;

	if (!member->awake)
		return;
	if (member->waits > 0.0f)
	{
		member->waits -= delta;
		return;
	}
	foe = member->foe >= 0 ? nth (self, (guint)member->foe) : NULL;
	if (foe == NULL)
	{
		/* to where it was loud, and around there */
		if (member->hears && head_for (self, member, intent, member->heard, 0.55f * member->runs, delta) < 1.5f)
		{
			member->hears = FALSE;
			intent->move[0] = intent->move[1] = 0.0f;
		}
		return;
	}
	lcy_actor_get_position (member->actor, at);
	lcy_actor_get_position (foe->actor, to);
	far = hypotf (to[0] - at[0], to[2] - at[2]);
	if (member->sees && far < ARMS)
	{
		intent->looks = TRUE;
		memcpy (intent->look, to, sizeof intent->look);
		intent->grabs = lcy_actor_can_grab (member->actor);
		if (lcy_actor_take_bite (member->actor) && lcy_rules_may_hurt (self->rules, lcy_actor_get_side (member->actor), lcy_actor_get_side (foe->actor)))
			lcy_actor_hurt (foe->actor, 14.0f, TRUE);
		return;
	}
	(void)lcy_actor_take_bite (member->actor);
	/* by the way they went; and when that cannot be seen from here, straight at them */
	if (!member->sees)
		(void)find_trail (self, member, foe, to);
	(void)head_for (self, member, intent, to, member->runs, delta);
}

/* Gun up, on them, and in bursts: long ones when they are near. */
static void
shoot(
	LcySession    *self,
	Member        *member,
	LcyWalkIntent *intent,
	gfloat         delta
){
	Member *foe = nth (self, (guint)member->foe);
	gfloat  at[3];
	gfloat  own[3];
	gfloat  far;
	guint   i;

	lcy_actor_get_position (member->actor, own);
	lcy_actor_get_position (foe->actor, at);
	far = hypotf (at[0] - own[0], at[2] - own[2]);
	at[1] += 1.22f;
	intent->looks = intent->aims = TRUE;
	/* nobody waits for teeth: backwards, as long as their order leaves them where they are */
	if (foe->mind == LCY_MIND_INFECTED && far < 4.5f && intent->move[0] == 0.0f && intent->move[1] == 0.0f)
	{
		intent->move[0] = -1.7f * (at[0] - own[0]) / MAX (far, 0.1f);
		intent->move[1] = -1.7f * (at[2] - own[2]) / MAX (far, 0.1f);
	}
	for (i = 0; i < 3; i++)
		intent->look[i] = at[i] + member->miss[i] * far * 0.011f;
	member->on_target += delta;
	if (member->on_target < 0.45f)
		return;
	if (member->pause > 0.0f)
	{
		member->pause -= delta;
		return;
	}
	if (member->burst <= 0.0f)
	{
		member->burst = (gfloat)g_rand_double_range (self->chance, 0.22, 0.45) * (far < 9.0f ? 2.6f : 1.0f);
		for (i = 0; i < 3; i++)
			member->miss[i] = (gfloat)g_rand_double_range (self->chance, -1.0, 1.0);
	}
	/* never through one of their own */
	for (i = 0; i < self->members->len; i++)
	{
		Member *other = nth (self, i);
		gfloat  there[3];
		gfloat  along;
		gfloat  aside;

		if (other == member || lcy_actor_is_down (other->actor) || is_foe (self, member, other))
			continue;
		lcy_actor_get_position (other->actor, there);
		along = ((there[0] - own[0]) * (at[0] - own[0]) + (there[2] - own[2]) * (at[2] - own[2])) / MAX (far, 0.1f);
		aside = fabsf ((there[0] - own[0]) * (at[2] - own[2]) - (there[2] - own[2]) * (at[0] - own[0])) / MAX (far, 0.1f);
		if (along > 0.0f && along < far && aside < 0.55f)
			return;
	}
	intent->fires = TRUE;
	member->burst -= delta;
	if (member->burst <= 0.0f)
		member->pause = (gfloat)g_rand_double_range (self->chance, 0.25, 0.65);
}

/* Who runs up to a sharp corner slows down before it, or ends up beyond it. */
static gfloat
slow_for_corner(
	Member         *member,
	const LcyOrder *order
){
	const gfloat *corner = order->places[member->leg];
	const gfloat *next = member->leg + 1u < order->n_places ? order->places[member->leg + 1u] : NULL;
	gfloat        at[3];
	gfloat        in[2];
	gfloat        out[2];
	gfloat        size;
	gfloat        through;
	gfloat        far;

	lcy_actor_get_position (member->actor, at);
	in[0] = corner[0] - at[0];
	in[1] = corner[1] - at[2];
	far = hypotf (in[0], in[1]);
	/* the last place is one to stop at */
	through = 0.5f;
	if (next != NULL)
	{
		out[0] = next[0] - corner[0];
		out[1] = next[1] - corner[1];
		size = MAX (far * hypotf (out[0], out[1]), 1e-4f);
		through = MAX (order->pace * 0.5f * (1.0f + (in[0] * out[0] + in[1] * out[1]) / size), 1.0f);
	}
	return MIN (order->pace, sqrtf (through * through + 2.0f * 3.4f * far));
}

static void
think_led(
	LcySession    *self,
	Member        *member,
	LcyWalkIntent *intent,
	gfloat         delta
){
	const LcyOrder *order = &member->order;
	gboolean        there;
	gint            leader;

	if (member->leg < order->n_places)
	{
		const gfloat to[3] = { order->places[member->leg][0], 0.0f, order->places[member->leg][1] };

		if (head_for (self, member, intent, to, slow_for_corner (member, order), delta) < (member->leg + 1u < order->n_places ? 0.22f : 0.18f))
			member->leg++;
	}
	there = member->leg >= order->n_places;
	if (there)
		intent->move[0] = intent->move[1] = 0.0f;
	leader = there ? find (self, order->follow) : -1;
	if (leader >= 0)
	{
		Member *whom = nth (self, (guint)leader);
		gfloat  at[3];
		gfloat  to[3];
		gfloat  far;

		lcy_actor_get_position (member->actor, at);
		lcy_actor_get_position (whom->actor, to);
		far = hypotf (to[0] - at[0], to[2] - at[2]);
		if (far > 2.6f && find_trail (self, member, whom, to))
			(void)head_for (self, member, intent, to, far > 8.0f ? 3.4f : MAX (order->pace, 1.3f), delta);
	}
	intent->low = order->low;
	intent->searches = order->searches && there;
	intent->points = order->points && there;
	intent->lights = order->lights;
	if (order->looks && (there || order->ready))
	{
		intent->looks = TRUE;
		memcpy (intent->look, order->look, sizeof intent->look);
	}
	intent->aims = order->ready;
	if (order->fights && member->foe >= 0 && member->sees && !intent->searches && !intent->points)
		shoot (self, member, intent, delta);
	else
		member->on_target = member->burst = 0.0f;
}

/* Hears the gun of somebody; a level knows who holds what after its first step. */
static void
listen_to_gun(
	LcySession *self,
	guint       index
){
	Member              *member = nth (self, index);
	LrgFirearmComponent *gun;

	gun = member->fired == 0 ? lcy_actor_get_gun (member->actor) : NULL;
	if (gun != NULL)
		member->fired = g_signal_connect_data (gun, "fired", G_CALLBACK (on_fired), hook_new (self, index), hook_free, (GConnectFlags)0);
}

/* Nobody stands in somebody else. */
static void
push_apart(
	LcySession    *self,
	guint          index,
	LcyWalkIntent *intent
){
	gfloat own[3];
	guint  i;

	lcy_actor_get_position (nth (self, index)->actor, own);
	for (i = 0; i < self->members->len; i++)
	{
		gfloat at[3];
		gfloat far;

		if (i == index || lcy_actor_is_down (nth (self, i)->actor) || lcy_actor_get_car (nth (self, i)->actor) != NULL)
			continue;
		lcy_actor_get_position (nth (self, i)->actor, at);
		far = hypotf (own[0] - at[0], own[2] - at[2]);
		if (far >= 0.72f || fabsf (own[1] - at[1]) > 1.6f)
			continue;
		if (far < 0.01f)
		{
			intent->move[0] += i < index ? 1.0f : -1.0f;
			continue;
		}
		intent->move[0] += 5.0f * (0.72f - far) * (own[0] - at[0]) / far;
		intent->move[1] += 5.0f * (0.72f - far) * (own[2] - at[2]) / far;
	}
}

static void
leave_trail(
	Member *member
){
	const gfloat *last = member->n_trail > 0 ? member->trail[(member->n_trail - 1u) % TRAIL_PLACES] : NULL;
	gfloat        at[3];

	lcy_actor_get_position (member->actor, at);
	if (last != NULL && hypotf (at[0] - last[0], at[2] - last[2]) < TRAIL_EVERY)
		return;
	memcpy (member->trail[member->n_trail % TRAIL_PLACES], at, sizeof at);
	member->n_trail++;
}

static Pad *
find_pad(
	LcySession  *self,
	const gchar *name
){
	guint i;

	for (i = 0; i < self->pads->len; i++)
		if (g_strcmp0 (g_array_index (self->pads, Pad, i).name, name) == 0)
			return &g_array_index (self->pads, Pad, i);
	return NULL;
}

LcyKeypad *
lcy_session_add_keypad(
	LcySession   *self,
	const gchar  *name,
	const gfloat *at,
	gfloat        yaw,
	const gchar  *code
){
	g_autofree gchar *drawn = NULL;
	Pad               pad;

	g_return_val_if_fail (LCY_IS_SESSION (self) && name != NULL, NULL);

	if (code == NULL)
		code = drawn = lcy_keypad_draw_code (self->seed, name);
	memset (&pad, 0, sizeof pad);
	pad.lock = lcy_keypad_new (code);
	if (pad.lock == NULL)
		return NULL;
	pad.name = g_strdup (name);
	memcpy (pad.at, at, sizeof pad.at);
	pad.yaw = yaw;
	pad.typist = -1;
	g_array_append_val (self->pads, pad);
	return pad.lock;
}

LcyKeypad *
lcy_session_get_keypad(
	LcySession  *self,
	const gchar *name
){
	const Pad *pad;

	g_return_val_if_fail (LCY_IS_SESSION (self), NULL);

	pad = find_pad (self, name);
	return pad != NULL ? pad->lock : NULL;
}

gboolean
lcy_session_type(
	LcySession  *self,
	const gchar *who,
	const gchar *keypad,
	const gchar *keys
){
	Pad *pad;

	g_return_val_if_fail (LCY_IS_SESSION (self), FALSE);

	pad = find_pad (self, keypad);
	if (pad == NULL || find (self, who) < 0)
		return FALSE;
	/* who types already goes on with what they are told now */
	if (pad->typist == find (self, who) && pad->keys != NULL && keys != NULL)
	{
		gchar *more = g_strconcat (pad->keys, keys, NULL);

		g_free (pad->keys);
		pad->keys = more;
		return TRUE;
	}
	pad->typist = find (self, who);
	g_free (pad->keys);
	pad->keys = g_strdup (keys != NULL ? keys : lcy_keypad_get_code (pad->lock));
	pad->next = 0;
	/* an arm takes a moment to get there */
	pad->time = -0.55f;
	return TRUE;
}

const gchar *
lcy_session_find_keypad(
	LcySession   *self,
	const gfloat *at
){
	guint i;

	g_return_val_if_fail (LCY_IS_SESSION (self), NULL);

	for (i = 0; i < self->pads->len; i++)
	{
		const Pad *pad = &g_array_index (self->pads, Pad, i);

		if (hypotf (pad->at[0] - at[0], pad->at[2] - at[2]) < 1.3f && fabsf (pad->at[1] - 1.4f - at[1]) < 1.0f)
			return pad->name;
	}
	return NULL;
}

/* A finger hovers over the next key, goes down on it and comes back. */
static void
go_on_typing(
	LcySession *self,
	guint       which,
	gfloat      delta
){
	Pad      *pad = &g_array_index (self->pads, Pad, which);
	LcyActor *actor;
	gfloat    before;
	gfloat    right;
	gfloat    up;
	gfloat    off;
	gfloat    tip[3];
	gchar     key;

	if (pad->typist < 0)
		return;
	actor = nth (self, (guint)pad->typist)->actor;
	key = pad->keys != NULL ? pad->keys[pad->next] : '\0';
	if (key == '\0' || lcy_actor_is_down (actor) || !lcy_keypad_find_key (key, &right, &up))
	{
		lcy_actor_touch (actor, NULL);
		pad->typist = -1;
		return;
	}
	before = pad->time;
	pad->time += delta;
	off = pad->time > KEY_DOWN - 0.07f && pad->time < KEY_UP ? 0.002f : KEY_HOVERS;
	/* its front looks along its yaw; to the right of who stands before it is to its left */
	tip[0] = pad->at[0] + off * cosf (pad->yaw) + right * sinf (pad->yaw);
	tip[1] = pad->at[1] + up;
	tip[2] = pad->at[2] - off * sinf (pad->yaw) + right * cosf (pad->yaw);
	lcy_actor_touch (actor, tip);
	if (before < KEY_DOWN && pad->time >= KEY_DOWN)
	{
		const LcyKeypadAnswer answer = lcy_keypad_press (pad->lock, key);
		g_autofree gchar     *name = g_strdup (pad->name);

		g_signal_emit (self, signals[SIGNAL_KEY_PRESSED], 0, name, (gint)answer);
		/* whoever heard of it may have changed the list */
		pad = &g_array_index (self->pads, Pad, which);
	}
	if (pad->time >= KEY_TAKES)
	{
		pad->time = 0.0f;
		pad->next++;
	}
}

void
lcy_session_step(
	LcySession *self,
	gfloat      delta
){
	g_autofree LcyWalkIntent *wants = NULL;
	guint                     i;

	g_return_if_fail (LCY_IS_SESSION (self));
	g_return_if_fail (delta > 0.0f);

	for (i = 0; i < self->pads->len; i++)
		go_on_typing (self, i, delta);
	/* all decide on what they see now, and then all move: nobody is first */
	wants = g_new0 (LcyWalkIntent, MAX (self->members->len, 1u));
	for (i = 0; i < self->members->len; i++)
	{
		Member *member = nth (self, i);

		listen_to_gun (self, i);
		member->since_shot += delta;
		if (lcy_actor_is_down (member->actor) || lcy_actor_get_car (member->actor) != NULL)
			continue;
		if (member->mind != LCY_MIND_NONE && (member->mind != LCY_MIND_INFECTED || member->awake))
		{
			member->looks_in -= delta;
			if (member->looks_in <= 0.0f)
			{
				member->looks_in += LOOKS;
				look_around (self, member);
			}
		}
		if (member->mind == LCY_MIND_NONE)
			wants[i] = member->intent;
		else if (member->mind == LCY_MIND_LED)
			think_led (self, member, &wants[i], delta);
		else
			think_infected (self, member, &wants[i], delta);
		push_apart (self, i, &wants[i]);
	}
	for (i = 0; i < self->members->len; i++)
	{
		lcy_actor_step (nth (self, i)->actor, &wants[i], delta);
		leave_trail (nth (self, i));
		if (lcy_actor_is_searching (nth (self, i)->actor))
		{
			gfloat at[3];
			gint   box;

			lcy_actor_get_position (nth (self, i)->actor, at);
			box = lcy_loot_find_near (self->loot, at);
			if (box >= 0)
				(void)lcy_loot_search (self->loot, lcy_actor_get_name (nth (self, i)->actor), (guint)box, delta);
		}
	}
}
