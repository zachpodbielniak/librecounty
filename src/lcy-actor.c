/* lcy-actor.c - somebody on their feet
 *
 * Copyright 2027 Zach Podbielniak
 * SPDX-License-Identifier: AGPL-3.0-or-later
 *
 * An actor does what an intent says, as well as a body can: it takes time to get
 * going and to turn round, walls are in the way, and who was hit reels.  How it looks
 * is for the components of the engine: person3d walks, shooter3d holds the gun,
 * living3d falls.
 */

#include "lcy-actor.h"

#include <math.h>
#include <string.h>

#define RADIUS   (0.28f)
#define UPRIGHT  (1.78f)
#define CROUCHED (1.20f)
#define GRAVITY  (9.81f)
/* m/s2 that legs manage */
#define PACE     (7.0f)
#define BRAKE    (6.5f)
/* radians a second a body turns with */
#define TURNS    (5.5f)
/* seconds of a grab: until the teeth close, and until hands are free again */
#define BITES    (0.44f)
#define GRABS    (1.25f)
#define REELS    (0.70f)

/* m before the edge of the seat that somebody stands who gets in, and beside the sill */
#define DOOR_AHEAD (0.30f)
#define DOOR_ASIDE (0.60f)
/* seconds: to sit down or get up, until a hand is at a handle, and that it goes along with the door */
#define SEAT_TAKES (1.75f)
#define HAND_TAKES (0.32f)
#define DOOR_TAKES (0.50f)
/* seconds that a gun takes from the hands to the back */
#define SLING_TAKES (0.40f)

/* Getting into a car and out again, one after the other. */
typedef enum
{
	RIDE_NONE,
	RIDE_COMES,     /* to the handle */
	RIDE_OPENS,
	RIDE_PASSES,    /* round the edge of the open door */
	RIDE_SITS_DOWN,
	RIDE_SHUTS,
	RIDE_RIDES,
	RIDE_UNLOCKS,   /* opens it from within */
	RIDE_GETS_UP,
	RIDE_STEPS_BACK,
	RIDE_LEAVES     /* shuts it from outside */
} RideStage;

/* Where handles are on the doors of the cars that are driven, from the hinge, for the left one. */
static const struct
{
	gfloat hinge;       /* m ahead of the middle of the car: that tells them apart */
	gfloat outside[3];
	gfloat inside[3];
} handles[] = {
	{ 0.94f, { -0.930f, 0.665f, -0.075f }, { -0.500f, 0.590f, 0.040f } },
	{ 0.78f, { -1.060f, 0.560f, -0.068f }, { -0.560f, 0.490f, 0.045f } }
};

struct _LcyActor
{
	GObject parent_instance;

	gchar                  *name;
	gchar                  *faction;
	LcySide                 side;
	LrgWorld3D             *world;
	LrgEntity3D            *entity;
	LrgPersonComponent     *person;
	LrgShooterComponent    *shooter;
	LrgCharacterController *controller;
	LrgEntity3D            *light;
	LrgEntity3D            *glow;       /* what comes back from where it shines */

	gfloat   at[3];
	gfloat   way[2];
	gfloat   fall;
	gfloat   yaw;
	gboolean grounded;
	gboolean blocked;
	gboolean down;
	gfloat   health;
	gfloat   toughness;
	gfloat   reels;
	gfloat   grabs;
	gboolean bites;
	gfloat   stoops;
	/* what they ride in, on which side, and how far they are with that */
	LrgEntity3D *car;
	gchar    *seat;             /* NULL for who drives */
	gfloat   side_of_car;
	RideStage ride;
	gfloat   ride_time;
	gboolean hurries;           /* leaves the door open */
	/* the gun on the back: 0 in the hands to 1 */
	gfloat   slung;
	gboolean slings;
	gfloat   held[16];
	/* where a fingertip is wanted */
	gboolean touches;
	gboolean reached;
	gfloat   tip[3];
	gboolean low;
	gboolean left;              /* the animation knows that they sit on the left */
	gboolean searches;
	gboolean points;
	gboolean raised;
	gboolean stowed;        /* the gun, while hands do something else */
};

enum
{
	SIGNAL_DOOR,
	N_SIGNALS
};

static guint signals[N_SIGNALS];

G_DEFINE_TYPE (LcyActor, lcy_actor, G_TYPE_OBJECT)

static void
lcy_actor_finalize(
	GObject *object
){
	LcyActor *self = LCY_ACTOR (object);

	g_clear_object (&self->controller);
	g_clear_object (&self->car);
	g_free (self->seat);
	g_clear_object (&self->light);
	g_clear_object (&self->glow);
	g_clear_object (&self->entity);
	g_clear_object (&self->world);
	g_free (self->faction);
	g_free (self->name);
	G_OBJECT_CLASS (lcy_actor_parent_class)->finalize (object);
}

static void
lcy_actor_class_init(
	LcyActorClass *klass
){
	G_OBJECT_CLASS (klass)->finalize = lcy_actor_finalize;
	/**
	 * LcyActor::door:
	 * @self: an actor
	 * @opens: whether it swings open now, or shut
	 *
	 * They have moved the door of a car, which stands beside them.
	 */
	signals[SIGNAL_DOOR] = g_signal_new ("door", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST, 0, NULL, NULL, NULL, G_TYPE_NONE, 1, G_TYPE_BOOLEAN);
}

static void
lcy_actor_init(
	LcyActor *self
){
	self->health = 100.0f;
	self->toughness = 1.0f;
	self->grounded = TRUE;
}

LcyActor *
lcy_actor_new(
	LrgWorld3D   *world,
	const gchar  *name,
	const gchar  *faction,
	gboolean      player,
	GError      **error
){
	g_autoptr(LcyActor) self = NULL;
	LrgEntity3D        *entity;
	LrgComponent       *living;
	gfloat              q[4];

	g_return_val_if_fail (LRG_IS_WORLD3D (world), NULL);
	g_return_val_if_fail (name != NULL && faction != NULL, NULL);

	entity = lrg_world3d_find_by_name (world, name);
	if (entity == NULL || lrg_entity3d_get_component (entity, LRG_TYPE_PERSON_COMPONENT) == NULL)
	{
		g_set_error (error, G_IO_ERROR, G_IO_ERROR_NOT_FOUND, "there is no person called %s in this level", name);
		return NULL;
	}
	self = (LcyActor *)g_object_new (LCY_TYPE_ACTOR, NULL);
	self->name = g_strdup (name);
	self->faction = g_strdup (faction);
	self->side.faction = self->faction;
	self->side.player = player;
	self->world = (LrgWorld3D *)g_object_ref (world);
	self->entity = (LrgEntity3D *)g_object_ref (entity);
	self->person = LRG_PERSON_COMPONENT (lrg_entity3d_get_component (entity, LRG_TYPE_PERSON_COMPONENT));
	self->shooter = (LrgShooterComponent *)lrg_entity3d_get_component (entity, LRG_TYPE_SHOOTER_COMPONENT);
	if (self->shooter != NULL)
		g_object_set (self->shooter, "raised", FALSE, NULL);
	/* a hit is played as long as they stand; physics takes those who go down */
	living = lrg_entity3d_get_component (entity, LRG_TYPE_LIVING_COMPONENT);
	if (living != NULL)
		lrg_component_set_enabled (living, FALSE);
	{
		g_autofree gchar *light = NULL;

		light = g_strconcat (name, "Light", NULL);
		self->light = lrg_world3d_find_by_name (world, light);
		if (self->light != NULL)
			(void)g_object_ref (self->light);
		g_free (light);
		light = g_strconcat (name, "Glow", NULL);
		self->glow = lrg_world3d_find_by_name (world, light);
		if (self->glow != NULL)
			(void)g_object_ref (self->glow);
	}
	self->controller = lrg_character_controller_new (RADIUS, UPRIGHT);
	lrg_character_controller_set_step_height (self->controller, 0.38f);
	lrg_entity3d_get_world_position (entity, self->at);
	lrg_entity3d_get_world_rotation (entity, q);
	/* of a turn about y alone */
	self->yaw = 2.0f * atan2f (q[1], q[3]);
	return (LcyActor *)g_steal_pointer (&self);
}

const gchar *
lcy_actor_get_name(
	LcyActor *self
){
	g_return_val_if_fail (LCY_IS_ACTOR (self), NULL);

	return self->name;
}

const LcySide *
lcy_actor_get_side(
	LcyActor *self
){
	g_return_val_if_fail (LCY_IS_ACTOR (self), NULL);

	return &self->side;
}

LrgEntity3D *
lcy_actor_get_entity(
	LcyActor *self
){
	g_return_val_if_fail (LCY_IS_ACTOR (self), NULL);

	return self->entity;
}

LrgFirearmComponent *
lcy_actor_get_gun(
	LcyActor *self
){
	g_return_val_if_fail (LCY_IS_ACTOR (self), NULL);

	return self->shooter != NULL ? lrg_shooter_component_get_gun (self->shooter) : NULL;
}

void
lcy_actor_get_position(
	LcyActor *self,
	gfloat   *out
){
	g_return_if_fail (LCY_IS_ACTOR (self));

	memcpy (out, self->at, sizeof self->at);
}

void
lcy_actor_place(
	LcyActor     *self,
	const gfloat *at,
	gfloat        yaw
){
	const gfloat axis[3] = { 0.0f, 1.0f, 0.0f };
	gfloat       q[4];

	g_return_if_fail (LCY_IS_ACTOR (self));

	memcpy (self->at, at, sizeof self->at);
	self->way[0] = self->way[1] = self->fall = 0.0f;
	self->yaw = yaw;
	lrg_math3d_quat_from_axis_angle (axis, yaw, q);
	lrg_entity3d_set_world_position (self->entity, self->at);
	lrg_entity3d_set_world_rotation (self->entity, q);
}

void
lcy_actor_get_eye(
	LcyActor *self,
	gfloat   *out
){
	g_return_if_fail (LCY_IS_ACTOR (self));

	memcpy (out, self->at, sizeof self->at);
	out[1] += 1.62f - 0.45f * self->stoops;
}

gfloat
lcy_actor_get_yaw(
	LcyActor *self
){
	g_return_val_if_fail (LCY_IS_ACTOR (self), 0.0f);

	return self->yaw;
}

gfloat
lcy_actor_get_speed(
	LcyActor *self
){
	g_return_val_if_fail (LCY_IS_ACTOR (self), 0.0f);

	return hypotf (self->way[0], self->way[1]);
}

gboolean
lcy_actor_is_blocked(
	LcyActor *self
){
	g_return_val_if_fail (LCY_IS_ACTOR (self), FALSE);

	return self->blocked;
}

gfloat
lcy_actor_get_health(
	LcyActor *self
){
	g_return_val_if_fail (LCY_IS_ACTOR (self), 0.0f);

	return self->health;
}

gboolean
lcy_actor_is_down(
	LcyActor *self
){
	g_return_val_if_fail (LCY_IS_ACTOR (self), TRUE);

	return self->down;
}

void
lcy_actor_set_toughness(
	LcyActor *self,
	gfloat    toughness
){
	g_return_if_fail (LCY_IS_ACTOR (self));

	self->toughness = MAX (toughness, 0.0f);
}

gboolean
lcy_actor_can_grab(
	LcyActor *self
){
	g_return_val_if_fail (LCY_IS_ACTOR (self), FALSE);

	return !self->down && self->grabs <= 0.0f && self->reels <= 0.0f;
}

gboolean
lcy_actor_take_bite(
	LcyActor *self
){
	gboolean bites;

	g_return_val_if_fail (LCY_IS_ACTOR (self), FALSE);

	bites = self->bites;
	self->bites = FALSE;
	return bites;
}

gboolean
lcy_actor_is_searching(
	LcyActor *self
){
	g_return_val_if_fail (LCY_IS_ACTOR (self), FALSE);

	return self->searches && self->stoops > 0.8f;
}

/* The flashlight is held beside the gun and shines where they look. */
static void
carry_light(
	LcyActor            *self,
	const LcyWalkIntent *intent
){
	gfloat at[3];
	gfloat to[3];
	gfloat euler[3];
	gfloat side;

	if (self->light == NULL)
		return;
	lrg_entity3d_set_visible (self->light, intent->lights && !self->down && self->car == NULL);
	if (self->glow != NULL)
		lrg_entity3d_set_visible (self->glow, intent->lights && !self->down && self->car == NULL);
	if (!intent->lights)
		return;
	lcy_actor_get_eye (self, at);
	side = 0.16f;
	at[0] += 0.52f * cosf (self->yaw) + side * sinf (self->yaw);
	at[1] -= 0.24f;
	at[2] += -0.52f * sinf (self->yaw) + side * cosf (self->yaw);
	if (intent->looks || intent->searches)
		memcpy (to, intent->look, sizeof to);
	if (!intent->looks)
	{
		to[0] = at[0] + 4.0f * cosf (self->yaw);
		to[1] = at[1] - (intent->searches ? 3.0f : 0.5f);
		to[2] = at[2] - 4.0f * sinf (self->yaw);
	}
	/* light goes along -Z of its entity */
	euler[0] = atan2f (to[1] - at[1], hypotf (to[0] - at[0], to[2] - at[2]));
	euler[1] = atan2f (-(to[0] - at[0]), -(to[2] - at[2]));
	euler[2] = 0.0f;
	lrg_entity3d_set_position (self->light, at);
	lrg_entity3d_set_rotation_euler (self->light, euler);
	if (self->glow != NULL)
	{
		const gfloat far = MAX (hypotf (to[0] - at[0], to[2] - at[2]), 0.1f);
		const gfloat off = MIN (1.3f, 0.7f * far);

		at[0] += off * (to[0] - at[0]) / far;
		at[1] += 0.25f;
		at[2] += off * (to[2] - at[2]) / far;
		lrg_entity3d_set_position (self->glow, at);
	}
}

/* A switch of the animation, when it has one of that name. */
static void
tell_graph(
	LcyActor    *self,
	const gchar *name,
	gboolean     value,
	gboolean    *known
){
	LrgAnimGraph *graph;
	guint         i;

	if (*known == value)
		return;
	graph = lrg_person_component_get_graph (self->person);
	/* the body may not be made yet: then it is told later */
	if (graph == NULL)
		return;
	for (i = 0; i < lrg_anim_graph_get_parameter_count (graph); i++)
		if (g_strcmp0 (lrg_anim_graph_get_parameter_name (graph, i), name) == 0)
			lrg_anim_graph_set_bool (graph, name, value);
	*known = value;
}

/* Muscles let go; what happens then is for physics. */
static void
go_down(
	LcyActor *self
){
	LrgFirearmComponent *gun;
	LrgComponent        *living;

	self->down = TRUE;
	self->health = 0.0f;
	self->grabs = self->reels = 0.0f;
	self->bites = FALSE;
	gun = lcy_actor_get_gun (self);
	if (gun != NULL)
		lrg_firearm_component_set_trigger (gun, FALSE);
	living = lrg_entity3d_get_component (self->entity, LRG_TYPE_LIVING_COMPONENT);
	if (living != NULL)
	{
		gfloat push[3];

		lrg_component_set_enabled (living, TRUE);
		g_object_set (living, "rises", FALSE, NULL);
		/* who was running goes on a little */
		push[0] = self->way[0] * 9.0f;
		push[1] = 0.0f;
		push[2] = self->way[1] * 9.0f;
		(void)lrg_living_component_push (LRG_LIVING_COMPONENT (living), "chest", push, NULL);
	}
	g_object_set (self->person, "strength", 0.0f, NULL);
}

void
lcy_actor_hurt(
	LcyActor *self,
	gfloat    amount,
	gboolean  reels
){
	g_return_if_fail (LCY_IS_ACTOR (self));

	if (self->down || self->toughness <= 0.0f)
		return;
	self->health -= amount / self->toughness;
	if (self->health <= 0.0f)
	{
		go_down (self);
		return;
	}
	if (reels && self->reels <= 0.0f)
	{
		self->reels = REELS;
		self->grabs = 0.0f;
		(void)lrg_person_component_perform (self->person, "reel");
	}
}

LrgEntity3D *
lcy_actor_get_car(
	LcyActor *self
){
	g_return_val_if_fail (LCY_IS_ACTOR (self), NULL);

	return self->car;
}

/* The gun goes on the back, or into the hands again. */
static void
sling_gun(
	LcyActor *self,
	gboolean  slings
){
	LrgFirearmComponent *gun;

	if (slings == self->slings)
		return;
	self->slings = slings;
	gun = lcy_actor_get_gun (self);
	if (gun == NULL)
		return;
	lrg_firearm_component_set_trigger (gun, FALSE);
	lrg_entity3d_get_world_matrix (lrg_component_get_entity (LRG_COMPONENT (gun)), self->held);
	lrg_component_set_enabled (LRG_COMPONENT (self->shooter), !slings);
}

/* Where a gun hangs on a sling: across the back with its muzzle up, or beside a pack. */
static gboolean
find_sling(
	LcyActor *self,
	gfloat   *out
){
	gfloat chest[3];
	gfloat neck[3];
	gfloat left[3];
	gfloat right[3];
	gfloat up[3];
	gfloat side[3];
	gfloat back[3];
	gfloat size;
	guint  k;

	if (!lrg_person_component_get_bone_position (self->person, "chest", chest) || !lrg_person_component_get_bone_position (self->person, "neck", neck)
	    || !lrg_person_component_get_bone_position (self->person, "upper_arm.L", left) || !lrg_person_component_get_bone_position (self->person, "upper_arm.R", right))
		return FALSE;
	for (k = 0; k < 3; k++)
	{
		up[k] = neck[k] - chest[k];
		side[k] = right[k] - left[k];
	}
	size = MAX (sqrtf (up[0] * up[0] + up[1] * up[1] + up[2] * up[2]), 1e-4f);
	for (k = 0; k < 3; k++)
		up[k] /= size;
	size = MAX (sqrtf (side[0] * side[0] + side[1] * side[1] + side[2] * side[2]), 1e-4f);
	for (k = 0; k < 3; k++)
		side[k] /= size;
	/* behind them is their right hand side turned about what is up */
	back[0] = side[1] * up[2] - side[2] * up[1];
	back[1] = side[2] * up[0] - side[0] * up[2];
	back[2] = side[0] * up[1] - side[1] * up[0];
	memset (out, 0, 16 * sizeof *out);
	out[15] = 1.0f;
	for (k = 0; k < 3; k++)
	{
		/* the muzzle looks along -Z of a gun, and leans to the right shoulder; its sights look away */
		const gfloat muzzle = 0.985f * up[k] + 0.17f * side[k];
		const gfloat across = 0.985f * side[k] - 0.17f * up[k];

		out[k] = -back[k];
		out[4 + k] = across;
		out[8 + k] = -muzzle;
		out[12 + k] = chest[k] + 0.215f * side[k] + 0.155f * back[k] - 0.02f * up[k];
	}
	return TRUE;
}

/* How a matrix without scale is turned. */
static void
find_turn(
	const gfloat *m,
	gfloat       *q
){
	const gfloat sum = m[0] + m[5] + m[10];
	gfloat       s;

	if (sum > 0.0f)
	{
		s = 2.0f * sqrtf (sum + 1.0f);
		q[0] = (m[6] - m[9]) / s;
		q[1] = (m[8] - m[2]) / s;
		q[2] = (m[1] - m[4]) / s;
		q[3] = 0.25f * s;
	}
	else
	{
		const guint i = m[5] > m[0] ? (m[10] > m[5] ? 2u : 1u) : (m[10] > m[0] ? 2u : 0u);
		const guint k = (i + 1u) % 3u;
		const guint l = (i + 2u) % 3u;

		s = 2.0f * sqrtf (MAX (m[5u * i] - m[5u * k] - m[5u * l] + 1.0f, 1e-6f));
		q[i] = 0.25f * s;
		q[3] = (m[4u * k + l] - m[4u * l + k]) / s;
		q[k] = (m[4u * i + k] + m[4u * k + i]) / s;
		q[l] = (m[4u * i + l] + m[4u * l + i]) / s;
	}
	lrg_math3d_quat_normalize (q, q);
}

/* Carries a gun that is not in the hands, and brings it there and back. */
static void
carry_slung(
	LcyActor *self,
	gfloat    delta
){
	LrgFirearmComponent *gun = lcy_actor_get_gun (self);
	LrgEntity3D         *entity;
	gfloat               hangs[16];
	gfloat               from[4];
	gfloat               to[4];
	gfloat               part;
	guint                k;

	if (gun == NULL)
		return;
	entity = lrg_component_get_entity (LRG_COMPONENT (gun));
	/* in a seat it lies somewhere behind them */
	lrg_entity3d_set_visible (entity, self->ride != RIDE_RIDES && self->ride != RIDE_SHUTS && self->ride != RIDE_UNLOCKS
	                                  && !(self->ride == RIDE_SITS_DOWN && self->ride_time > 0.6f * SEAT_TAKES) && !(self->ride == RIDE_GETS_UP && self->ride_time < 0.4f * SEAT_TAKES));
	self->slung = CLAMP (self->slung + (self->slings ? delta : -4.0f * delta) / SLING_TAKES, 0.0f, 1.0f);
	if (!self->slings || !find_sling (self, hangs))
		return;
	part = self->slung * self->slung * (3.0f - 2.0f * self->slung);
	if (part < 1.0f)
	{
		gfloat place[3];

		find_turn (self->held, from);
		find_turn (hangs, to);
		lrg_math3d_quat_slerp (from, to, part, to);
		for (k = 0; k < 3; k++)
			place[k] = self->held[12 + k] + part * (hangs[12 + k] - self->held[12 + k]);
		/* over the shoulder, and not through it */
		place[1] += 0.20f * sinf ((gfloat)G_PI * part);
		lrg_math3d_quat_to_matrix (to, hangs);
		memcpy (hangs + 12, place, sizeof place);
	}
	lrg_entity3d_set_world_matrix (entity, hangs);
}

static LrgEntity3D *
find_part(
	LcyActor    *self,
	const gchar *name
){
	return lrg_entity3d_find_child (self->car, name, TRUE);
}

static LrgEntity3D *
find_car_door(
	LcyActor *self
){
	return find_part (self, self->side_of_car > 0.0f ? "door-right" : "door-left");
}

static void
swing_door(
	LcyActor *self,
	gdouble   how_far
){
	LrgComponent *motor = lrg_entity3d_get_component (self->car, LRG_TYPE_MOTOR_VEHICLE_COMPONENT);

	if (motor != NULL)
		(void)lrg_motor_vehicle_component_open_door (LRG_MOTOR_VEHICLE_COMPONENT (motor), self->side_of_car > 0.0f ? "door-right" : "door-left", how_far);
	g_signal_emit (self, signals[SIGNAL_DOOR], 0, how_far > 0.5);
}

/* The hand of the side of the hinge goes to a handle, and along with it; without one it comes back. */
static void
hold_handle(
	LcyActor *self,
	gint      inside,
	gfloat    seconds
){
	LrgEntity3D *door = inside >= 0 ? find_car_door (self) : NULL;
	const gchar *hand = self->side_of_car > 0.0f ? "hand.R" : "hand.L";
	gfloat       m[16];
	gfloat       hinge[3];
	gfloat       at[3];
	guint        k;
	guint        kind;

	if (door == NULL)
	{
		(void)lrg_person_component_reach (self->person, hand, NULL, seconds);
		return;
	}
	lrg_entity3d_get_position (door, hinge);
	kind = fabsf (hinge[0] - handles[0].hinge) < fabsf (hinge[0] - handles[1].hinge) ? 0 : 1;
	lrg_entity3d_get_world_matrix (door, m);
	for (k = 0; k < 3; k++)
	{
		const gfloat *place = inside > 0 ? handles[kind].inside : handles[kind].outside;

		at[k] = m[12 + k] + m[k] * place[0] + m[4 + k] * place[1] - m[8 + k] * place[2] * self->side_of_car;
	}
	(void)lrg_person_component_reach (self->person, hand, at, seconds);
}

/* A place on the ground beside the car: @along ahead of its seat, @aside out from the door. */
static gfloat
find_beside(
	LcyActor *self,
	gfloat    along,
	gfloat    aside,
	gfloat   *out
){
	LrgEntity3D *door = find_car_door (self);
	LrgEntity3D *seat = find_part (self, self->seat != NULL ? self->seat : "driver");
	gfloat       m[16];
	gfloat       size;
	gfloat       ahead[2];
	gfloat       x = -0.1f;
	gfloat       z = 0.95f;
	gfloat       at[3];

	lrg_entity3d_get_world_matrix (self->car, m);
	/* only the way it looks counts: it may stand on a slope */
	size = MAX (hypotf (m[0], m[2]), 1e-4f);
	ahead[0] = m[0] / size;
	ahead[1] = m[2] / size;
	if (seat != NULL)
	{
		lrg_entity3d_get_position (seat, at);
		x = at[0];
	}
	if (door != NULL)
	{
		lrg_entity3d_get_position (door, at);
		z = fabsf (at[2]);
	}
	x += along;
	z = (z + aside) * self->side_of_car;
	out[0] = m[12] + ahead[0] * x - ahead[1] * z;
	out[1] = self->at[1];
	out[2] = m[14] + ahead[1] * x + ahead[0] * z;
	return atan2f (-ahead[1], ahead[0]);
}

/* Which way to walk to get beside the door, round the car when it is on its other side. */
static gfloat
head_for_door(
	LcyActor *self,
	gfloat   *wish
){
	gfloat m[16];
	gfloat to[3];
	gfloat ahead[2];
	gfloat here[2];
	gfloat size;
	gfloat far;

	(void)find_beside (self, -0.52f, 0.52f, to);
	far = hypotf (to[0] - self->at[0], to[2] - self->at[2]);
	lrg_entity3d_get_world_matrix (self->car, m);
	size = MAX (hypotf (m[0], m[2]), 1e-4f);
	ahead[0] = m[0] / size;
	ahead[1] = m[2] / size;
	here[0] = (self->at[0] - m[12]) * ahead[0] + (self->at[2] - m[14]) * ahead[1];
	here[1] = (self->at[2] - m[14]) * ahead[0] - (self->at[0] - m[12]) * ahead[1];
	if (here[1] * self->side_of_car < 1.15f)
	{
		const gfloat end = here[0] < 0.0f ? -3.9f : 3.3f;
		const gfloat x = end;
		/* along the side they are on, and then across before it or behind it */
		const gfloat z = fabsf (here[0]) < fabsf (end) - 0.3f ? (here[1] < 0.0f ? MIN (here[1], -1.55f) : MAX (here[1], 1.55f)) : 1.6f * self->side_of_car;

		to[0] = m[12] + ahead[0] * x - ahead[1] * z;
		to[2] = m[14] + ahead[1] * x + ahead[0] * z;
	}
	size = MAX (hypotf (to[0] - self->at[0], to[2] - self->at[2]), 1e-3f);
	wish[0] = (to[0] - self->at[0]) / size;
	wish[1] = (to[2] - self->at[2]) / size;
	return far;
}

static void
walk(
	LcyActor     *self,
	const gfloat *wish,
	gfloat        delta
);

static void
face(
	LcyActor *self,
	gfloat    yaw,
	gfloat    delta
){
	const gfloat turn = remainderf (yaw - self->yaw, 2.0f * (gfloat)G_PI);

	self->yaw += CLAMP (turn * 7.0f * delta, -TURNS * delta, TURNS * delta);
}

/* Walks there, and returns whether they are there. */
static gboolean
step_to(
	LcyActor     *self,
	const gfloat *to,
	gfloat        pace,
	gfloat        delta
){
	const gfloat far = hypotf (to[0] - self->at[0], to[2] - self->at[2]);
	gfloat       wish[2] = { 0.0f, 0.0f };

	if (far > 0.06f)
	{
		const gfloat speed = MIN (pace, 0.35f + 3.5f * far);

		wish[0] = speed * (to[0] - self->at[0]) / far;
		wish[1] = speed * (to[2] - self->at[2]) / far;
	}
	walk (self, wish, delta);
	return far <= 0.10f;
}

static void
next_ride(
	LcyActor  *self,
	RideStage  stage
){
	self->ride = stage;
	self->ride_time = 0.0f;
}

static void
take_seat(
	LcyActor *self,
	gfloat    seconds
){
	g_autofree gchar *path = NULL;

	path = self->seat != NULL ? g_strdup_printf ("%s/%s", lrg_entity3d_get_name (self->car), self->seat) : g_strdup (lrg_entity3d_get_name (self->car));
	tell_graph (self, "left", self->side_of_car < 0.0f, &self->left);
	g_object_set (self->person, "seat-time", seconds, self->seat != NULL ? "seat" : "drives", path, NULL);
}

/* One step of getting in or out.  Returns FALSE when there is nothing of that to do any more. */
static gboolean
go_on_riding(
	LcyActor *self,
	gfloat    delta
){
	const gfloat axis[3] = { 0.0f, 1.0f, 0.0f };
	gfloat       to[3];
	gfloat       wish[2];
	gfloat       q[4];
	gfloat       yaw;

	if (self->ride == RIDE_NONE)
		return FALSE;
	self->ride_time += delta;
	/* towards the car from beside it */
	yaw = find_beside (self, DOOR_AHEAD, DOOR_ASIDE, to);
	switch (self->ride)
	{
	case RIDE_COMES:
	{
		const gfloat far = head_for_door (self, wish);
		const gfloat pace = MIN (far > 3.5f ? 2.4f : 1.7f, 0.35f + 3.0f * far);

		wish[0] *= pace;
		wish[1] *= pace;
		if (far < 0.09f)
			wish[0] = wish[1] = 0.0f;
		walk (self, wish, delta);
		if (far > 0.5f)
			face (self, atan2f (-self->way[1], self->way[0]), delta);
		else
			face (self, yaw + 1.05f * self->side_of_car, delta);
		if (far < 0.12f || self->ride_time > 14.0f)
			next_ride (self, RIDE_OPENS);
		break;
	}
	case RIDE_OPENS:
		wish[0] = wish[1] = 0.0f;
		walk (self, wish, delta);
		face (self, yaw + 1.05f * self->side_of_car, delta);
		if (self->ride_time > 0.12f)
			hold_handle (self, 0, HAND_TAKES);
		if (self->ride_time - delta <= 0.50f && self->ride_time > 0.50f)
			swing_door (self, 1.0);
		if (self->ride_time > 0.50f + DOOR_TAKES)
		{
			hold_handle (self, -1, 0.35f);
			next_ride (self, RIDE_PASSES);
		}
		break;
	case RIDE_PASSES:
		face (self, yaw, delta);
		if (step_to (self, to, 1.2f, delta) || self->ride_time > 1.6f)
		{
			take_seat (self, SEAT_TAKES);
			next_ride (self, RIDE_SITS_DOWN);
		}
		break;
	case RIDE_SITS_DOWN:
		face (self, yaw, delta);
		if (self->ride_time > SEAT_TAKES)
			next_ride (self, RIDE_SHUTS);
		break;
	case RIDE_SHUTS:
		hold_handle (self, 1, HAND_TAKES);
		if (self->ride_time - delta <= 0.36f && self->ride_time > 0.36f)
			swing_door (self, 0.0);
		if (self->ride_time > 0.36f + 0.8f)
		{
			hold_handle (self, -1, 0.4f);
			next_ride (self, RIDE_RIDES);
		}
		break;
	case RIDE_RIDES:
		lrg_entity3d_get_world_position (self->car, self->at);
		return TRUE;
	case RIDE_UNLOCKS:
		hold_handle (self, 1, HAND_TAKES);
		if (self->ride_time - delta <= 0.34f && self->ride_time > 0.34f)
			swing_door (self, 1.0);
		if (self->ride_time > 0.34f + 0.55f)
		{
			hold_handle (self, -1, 0.3f);
			/* the ground beside the sill is where they will stand */
			lrg_entity3d_get_world_position (self->car, self->at);
			(void)find_beside (self, DOOR_AHEAD, DOOR_ASIDE, self->at);
			self->at[1] += 0.4f;
			lcy_actor_place (self, self->at, yaw);
			self->grounded = FALSE;
			g_object_set (self->person, "seat-time", SEAT_TAKES, "seat", NULL, "drives", NULL, NULL);
			next_ride (self, RIDE_GETS_UP);
		}
		else
			return TRUE;
		break;
	case RIDE_GETS_UP:
		wish[0] = wish[1] = 0.0f;
		walk (self, wish, delta);
		if (self->ride_time > SEAT_TAKES + 0.05f)
			next_ride (self, RIDE_STEPS_BACK);
		break;
	case RIDE_STEPS_BACK:
		(void)find_beside (self, -0.52f, 0.66f, to);
		face (self, yaw + 0.75f * self->side_of_car, delta);
		if (self->hurries || step_to (self, to, 1.5f, delta) || self->ride_time > 1.5f)
			next_ride (self, RIDE_LEAVES);
		break;
	case RIDE_LEAVES:
	default:
		wish[0] = wish[1] = 0.0f;
		walk (self, wish, delta);
		if (!self->hurries)
		{
			face (self, yaw + 0.75f * self->side_of_car, delta);
			hold_handle (self, 0, 0.25f);
			if (self->ride_time - delta <= 0.26f && self->ride_time > 0.26f)
				swing_door (self, 0.0);
		}
		if (self->hurries || self->ride_time > 0.26f + 0.55f)
		{
			hold_handle (self, -1, 0.35f);
			g_clear_object (&self->car);
			next_ride (self, RIDE_NONE);
			sling_gun (self, FALSE);
		}
		break;
	}
	lrg_math3d_quat_from_axis_angle (axis, self->yaw, q);
	lrg_entity3d_set_world_position (self->entity, self->at);
	lrg_entity3d_set_world_rotation (self->entity, q);
	return TRUE;
}

void
lcy_actor_ride(
	LcyActor     *self,
	LrgEntity3D  *car,
	const gchar  *seat,
	LcyRideManner manner
){
	g_return_if_fail (LCY_IS_ACTOR (self));

	if (self->down || (car != NULL && car == self->car))
		return;
	self->hurries = manner == LCY_RIDE_HURRIES;
	if (car != NULL)
	{
		(void)g_set_object (&self->car, car);
		g_free (self->seat);
		self->seat = g_strdup (seat);
		self->side_of_car = seat != NULL ? 1.0f : -1.0f;
		sling_gun (self, TRUE);
		if (manner == LCY_RIDE_AT_ONCE || find_car_door (self) == NULL)
		{
			take_seat (self, manner == LCY_RIDE_AT_ONCE ? 0.0f : SEAT_TAKES);
			self->slung = 1.0f;
			next_ride (self, RIDE_RIDES);
		}
		else
			next_ride (self, RIDE_COMES);
		return;
	}
	if (self->car == NULL)
		return;
	/* who is not in yet stays outside */
	if (self->ride == RIDE_COMES || self->ride == RIDE_OPENS || self->ride == RIDE_PASSES)
	{
		hold_handle (self, -1, 0.3f);
		next_ride (self, RIDE_LEAVES);
		return;
	}
	next_ride (self, RIDE_UNLOCKS);
}

gboolean
lcy_actor_is_seated(
	LcyActor *self
){
	g_return_val_if_fail (LCY_IS_ACTOR (self), FALSE);

	return self->ride == RIDE_RIDES;
}

void
lcy_actor_touch(
	LcyActor     *self,
	const gfloat *at
){
	g_return_if_fail (LCY_IS_ACTOR (self));

	if (at == NULL)
	{
		if (self->touches)
			(void)lrg_person_component_reach (self->person, "hand.R", NULL, 0.4f);
		self->touches = self->reached = FALSE;
		return;
	}
	self->touches = TRUE;
	memcpy (self->tip, at, sizeof self->tip);
}

/* The engine puts a fingertip somewhere; it goes into what the body stands before. */
static void
guide_finger(
	LcyActor *self
){
	const gfloat toward[3] = { cosf (self->yaw), 0.0f, -sinf (self->yaw) };

	if (self->touches)
		self->reached = lrg_person_component_press (self->person, "hand.R", self->tip, toward, 0.45f);
}

/* Where the feet get to in a step. */
static void
walk(
	LcyActor     *self,
	const gfloat *wish,
	gfloat        delta
){
	LrgDynamicsWorld *physics;
	LrgCharacterMove  moved;
	gfloat            more[2];
	gfloat            motion[3];
	gfloat            size;
	gfloat            most;

	more[0] = wish[0] - self->way[0];
	more[1] = wish[1] - self->way[1];
	size = hypotf (more[0], more[1]);
	most = (!self->grounded ? 1.0f : hypotf (wish[0], wish[1]) < hypotf (self->way[0], self->way[1]) ? BRAKE : PACE) * delta;
	self->way[0] += more[0] * (size > most ? most / size : 1.0f);
	self->way[1] += more[1] * (size > most ? most / size : 1.0f);
	self->blocked = FALSE;
	physics = lrg_world3d_get_physics (self->world);
	if (physics == NULL)
	{
		/* a level without bodies is flat */
		self->at[0] += self->way[0] * delta;
		self->at[2] += self->way[1] * delta;
		return;
	}
	if (lrg_character_controller_get_physics (self->controller) != physics)
		lrg_character_controller_set_physics (self->controller, physics, LRG_PHYSICS_LAYERS_ALL);
	lrg_character_controller_set_height (self->controller, UPRIGHT + (CROUCHED - UPRIGHT) * self->stoops);
	self->fall = (self->grounded && self->fall <= 0.0f ? 0.0f : self->fall) - GRAVITY * delta;
	motion[0] = self->way[0] * delta;
	motion[1] = self->fall * delta;
	motion[2] = self->way[1] * delta;
	memset (&moved, 0, sizeof moved);
	if (!lrg_character_controller_move (self->controller, self->at, motion, self->grounded && self->fall <= 0.0f, &moved))
		return;
	self->blocked = moved.hit_wall;
	if (moved.hit_wall)
	{
		self->way[0] = (moved.position[0] - self->at[0]) / delta;
		self->way[1] = (moved.position[2] - self->at[2]) / delta;
	}
	memcpy (self->at, moved.position, sizeof self->at);
	self->grounded = moved.grounded;
	if (moved.grounded)
		self->fall = 0.0f;
}

void
lcy_actor_step(
	LcyActor            *self,
	const LcyWalkIntent *intent,
	gfloat               delta
){
	const gfloat         axis[3] = { 0.0f, 1.0f, 0.0f };
	LrgFirearmComponent *gun;
	LrgComponent        *living;
	gfloat               wish[2];
	gfloat               q[4];
	gfloat               turn;
	gboolean             aims;

	g_return_if_fail (LCY_IS_ACTOR (self));
	g_return_if_fail (intent != NULL && delta > 0.0f);

	if (self->down)
		return;
	carry_slung (self, delta);
	if (go_on_riding (self, delta))
	{
		carry_light (self, intent);
		return;
	}
	memcpy (wish, intent->move, sizeof wish);
	/* hands first: a grab takes its time, and a hit ends it */
	if (self->reels > 0.0f)
	{
		self->reels -= delta;
		wish[0] *= 0.15f;
		wish[1] *= 0.15f;
	}
	if (self->grabs > 0.0f)
	{
		const gfloat before = self->grabs;

		self->grabs -= delta;
		if (before > GRABS - BITES && self->grabs <= GRABS - BITES)
			self->bites = TRUE;
		wish[0] *= 0.25f;
		wish[1] *= 0.25f;
	}
	else if (intent->grabs && self->reels <= 0.0f)
	{
		self->grabs = GRABS;
		(void)lrg_person_component_perform (self->person, "grab");
	}
	if (intent->searches)
		wish[0] = wish[1] = 0.0f;
	/* while physics has the body (a bullet, a push) it is where that puts it */
	living = lrg_entity3d_get_component (self->entity, LRG_TYPE_LIVING_COMPONENT);
	if (living != NULL && lrg_living_component_get_body (LRG_LIVING_COMPONENT (living)) != NULL)
	{
		lrg_entity3d_get_world_position (self->entity, self->at);
		self->way[0] = self->way[1] = self->fall = 0.0f;
		gun = lcy_actor_get_gun (self);
		if (gun != NULL)
			lrg_firearm_component_set_trigger (gun, FALSE);
		return;
	}
	self->stoops += CLAMP ((intent->low || intent->searches ? 1.0f : 0.0f) - self->stoops, -3.5f * delta, 3.5f * delta);
	tell_graph (self, "low", intent->low, &self->low);
	tell_graph (self, "search", intent->searches, &self->searches);
	tell_graph (self, "point", intent->points, &self->points);

	walk (self, wish, delta);

	/* who aims faces that; others face where they go */
	turn = 0.0f;
	if (intent->looks)
		turn = remainderf (atan2f (-(intent->look[2] - self->at[2]), intent->look[0] - self->at[0]) - self->yaw, 2.0f * (gfloat)G_PI);
	else if (hypotf (self->way[0], self->way[1]) > 0.25f)
		turn = remainderf (atan2f (-self->way[1], self->way[0]) - self->yaw, 2.0f * (gfloat)G_PI);
	self->yaw += CLAMP (turn * 9.0f * delta, -TURNS * delta, TURNS * delta);
	lrg_math3d_quat_from_axis_angle (axis, self->yaw, q);
	lrg_entity3d_set_world_position (self->entity, self->at);
	lrg_entity3d_set_world_rotation (self->entity, q);

	carry_light (self, intent);
	guide_finger (self);

	/* the gun goes up before the finger pulls, and not in a run or with full hands */
	gun = lcy_actor_get_gun (self);
	if (gun == NULL)
		return;
	/* who searches or types has no hand for it */
	if ((intent->searches || intent->points || self->touches) != self->stowed)
	{
		self->stowed = !self->stowed;
		lrg_firearm_component_set_trigger (gun, FALSE);
		sling_gun (self, self->stowed);
	}
	if (self->stowed)
		return;
	aims = intent->aims && intent->looks && !intent->searches && !intent->points && self->reels <= 0.0f;
	if (aims != self->raised)
	{
		g_object_set (self->shooter, "raised", aims, NULL);
		self->raised = aims;
	}
	if (aims)
		lrg_shooter_component_aim_at (self->shooter, intent->look);
	lrg_firearm_component_set_trigger (gun, aims && intent->fires && fabsf (turn) < 0.2f);
}
