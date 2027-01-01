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
#define BRAKE    (11.0f)
/* radians a second a body turns with */
#define TURNS    (5.5f)
/* seconds of a grab: until the teeth close, and until hands are free again */
#define BITES    (0.44f)
#define GRABS    (1.25f)
#define REELS    (0.70f)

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
	/* what they ride in, on which side, and seconds of getting out that are left */
	LrgEntity3D *car;
	gfloat   side_of_car;
	gfloat   gets_out;
	/* the fingertip, and the palm that brings it there */
	gboolean touches;
	gboolean reached;
	gfloat   tip[3];
	gfloat   palm[3];
	gboolean low;
	gboolean searches;
	gboolean points;
	gboolean raised;
	gboolean stowed;        /* the gun, while hands do something else */
};

G_DEFINE_TYPE (LcyActor, lcy_actor, G_TYPE_OBJECT)

static void
lcy_actor_finalize(
	GObject *object
){
	LcyActor *self = LCY_ACTOR (object);

	g_clear_object (&self->controller);
	g_clear_object (&self->car);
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

static void
show_gun(
	LcyActor *self,
	gboolean  shows
){
	LrgFirearmComponent *gun;

	gun = lcy_actor_get_gun (self);
	if (gun != NULL)
		lrg_entity3d_set_visible (lrg_component_get_entity (LRG_COMPONENT (gun)), shows);
	if (self->shooter != NULL)
		lrg_component_set_enabled (LRG_COMPONENT (self->shooter), shows);
}

/* The ground beside the door they get out at. */
static void
find_door(
	LcyActor *self,
	gfloat   *out,
	gfloat   *yaw
){
	gfloat q[4];
	gfloat at[3];
	gfloat ahead;

	lrg_entity3d_get_world_position (self->car, at);
	lrg_entity3d_get_world_rotation (self->car, q);
	/* only the way it looks counts: it may stand on a slope */
	ahead = atan2f (-2.0f * (q[0] * q[2] - q[3] * q[1]), 1.0f - 2.0f * (q[1] * q[1] + q[2] * q[2]));
	out[0] = at[0] + 0.35f * cosf (ahead) + 1.62f * self->side_of_car * sinf (ahead);
	out[1] = at[1] + 0.4f;
	out[2] = at[2] - 0.35f * sinf (ahead) + 1.62f * self->side_of_car * cosf (ahead);
	*yaw = ahead;
}

void
lcy_actor_ride(
	LcyActor    *self,
	LrgEntity3D *car,
	const gchar *seat
){
	g_return_if_fail (LCY_IS_ACTOR (self));

	if (self->down || car == self->car)
		return;
	if (car != NULL)
	{
		g_autofree gchar *path = NULL;

		(void)g_set_object (&self->car, car);
		self->side_of_car = seat != NULL ? 1.0f : -1.0f;
		path = seat != NULL ? g_strdup_printf ("%s/%s", lrg_entity3d_get_name (car), seat) : g_strdup (lrg_entity3d_get_name (car));
		g_object_set (self->person, seat != NULL ? "seat" : "drives", path, "seat-time", 1.4f, NULL);
		self->gets_out = 0.0f;
		show_gun (self, FALSE);
		return;
	}
	find_door (self, self->at, &self->yaw);
	lcy_actor_place (self, self->at, self->yaw);
	g_object_set (self->person, "seat", NULL, "drives", NULL, NULL);
	g_clear_object (&self->car);
	self->grounded = FALSE;
	self->gets_out = 1.7f;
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

/* The engine puts a palm somewhere; where the fingertip is then hangs on the hand.  So the
 * palm is moved by what the tip is off, step by step. */
static void
guide_finger(
	LcyActor *self
){
	gfloat last[3];
	gfloat joint[3];
	gfloat off;
	gfloat size;
	guint  i;

	if (!self->touches)
		return;
	if (!self->reached)
	{
		/* a hand's length before it, to begin with */
		self->palm[0] = self->tip[0] - 0.17f * cosf (self->yaw);
		self->palm[1] = self->tip[1] - 0.02f;
		self->palm[2] = self->tip[2] + 0.17f * sinf (self->yaw);
		self->reached = lrg_person_component_reach (self->person, "hand.R", self->palm, 0.45f);
		return;
	}
	if (!lrg_person_component_get_bone_position (self->person, "index3.R", last) || !lrg_person_component_get_bone_position (self->person, "index2.R", joint))
		return;
	size = MAX (sqrtf ((last[0] - joint[0]) * (last[0] - joint[0]) + (last[1] - joint[1]) * (last[1] - joint[1]) + (last[2] - joint[2]) * (last[2] - joint[2])), 1e-4f);
	for (i = 0; i < 3; i++)
	{
		/* the bone ends at a joint; the tip is 24 mm beyond it */
		off = self->tip[i] - (last[i] + 0.024f * (last[i] - joint[i]) / size);
		self->palm[i] += 0.22f * CLAMP (off, -0.08f, 0.08f);
	}
	(void)lrg_person_component_reach (self->person, "hand.R", self->palm, 0.0f);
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
	if (self->car != NULL)
	{
		carry_light (self, intent);
		lrg_entity3d_get_world_position (self->car, self->at);
		return;
	}
	memcpy (wish, intent->move, sizeof wish);
	if (self->gets_out > 0.0f)
	{
		self->gets_out -= delta;
		wish[0] = wish[1] = 0.0f;
		if (self->gets_out <= 0.0f)
			show_gun (self, TRUE);
	}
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
	if (gun == NULL || self->gets_out > 0.0f)
		return;
	/* who searches or types has no hand for it */
	if ((intent->searches || intent->points || self->touches) != self->stowed)
	{
		self->stowed = !self->stowed;
		lrg_firearm_component_set_trigger (gun, FALSE);
		show_gun (self, !self->stowed);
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
