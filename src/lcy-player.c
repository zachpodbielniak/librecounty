/* lcy-player.c - somebody at the keys
 *
 * Copyright 2027 Zach Podbielniak
 * SPDX-License-Identifier: AGPL-3.0-or-later
 *
 * A player is one more who fills in intents; the session does not know the difference.
 */

#include "lcy-player.h"

#include <math.h>
#include <string.h>

#define WALKS  (1.5f)
#define JOGS   (2.9f)
#define RUNS   (4.6f)
#define SNEAKS (1.5f)
/* metres arms and feet are from a door, a car */
#define DOOR   (1.9f)
#define CAR    (3.3f)
#define FULL   (240.0)
/* metres from the middle of a car to ahead of its bumper, and as far as somebody walks with a hook */
#define NOSE   (3.5f)
#define ROPE   (26.0f)

/* What the key to use something does now. */
typedef enum
{
	USE_NOTHING,
	USE_GET_OUT,
	USE_GET_IN,
	USE_SEARCH,
	USE_DOOR,
	USE_AIR,
	USE_KEYPAD
} Use;

struct _LcyPlayer
{
	GObject     parent_instance;

	LcyStage   *stage;
	LcyChapter *chapter;
	gchar      *who;
	gchar      *car;

	/* where they look, in degrees: to the left of +x, and up */
	gfloat      yaw;
	gfloat      pitch;
	gfloat      back;          /* metres the camera is behind them, as it is now */
	gfloat      heading;       /* of the car, and it lags */
	gboolean    begun;
	gboolean    cut;
	gboolean    driving;
	gboolean    glasses;
	gboolean    aims;
	gboolean    light;
	gboolean    bar;
	gboolean    searching;
	gfloat      was[2];        /* where the car was */
	gfloat      stands;        /* seconds a car has not moved that should */
	Use         use;
	LrgEntity3D *door;         /* of the world */
	gchar      *hint;
	LrgVehicleWinchComponent *winch;   /* of the car, which has a reference too */
};

G_DEFINE_FINAL_TYPE (LcyPlayer, lcy_player, G_TYPE_OBJECT)

static void
lcy_player_finalize(
	GObject *object
){
	LcyPlayer *self = LCY_PLAYER (object);

	g_clear_object (&self->winch);
	g_clear_object (&self->stage);
	g_clear_object (&self->chapter);
	g_free (self->who);
	g_free (self->car);
	g_free (self->hint);
	G_OBJECT_CLASS (lcy_player_parent_class)->finalize (object);
}

static void
lcy_player_class_init(
	LcyPlayerClass *klass
){
	G_OBJECT_CLASS (klass)->finalize = lcy_player_finalize;
}

static void
lcy_player_init(
	LcyPlayer *self
){
	self->back = 2.4f;
	self->cut = TRUE;
}

static LcyActor *
get_actor(
	LcyPlayer *self
){
	LcySession *session = lcy_stage_get_session (self->stage);

	return session != NULL && self->who != NULL ? lcy_session_get_actor (session, self->who) : NULL;
}

static LrgEntity3D *
get_car(
	LcyPlayer *self
){
	return self->car != NULL ? lrg_world3d_find_by_name (lcy_stage_get_world (self->stage), self->car) : NULL;
}

LcyPlayer *
lcy_player_new(
	LcyStage    *stage,
	LcyChapter  *chapter,
	const gchar *who,
	const gchar *car
){
	LcyPlayer *self;
	LcyActor  *actor;

	g_return_val_if_fail (LCY_IS_STAGE (stage) && LCY_IS_CHAPTER (chapter), NULL);

	self = (LcyPlayer *)g_object_new (LCY_TYPE_PLAYER, NULL);
	self->stage = (LcyStage *)g_object_ref (stage);
	self->chapter = (LcyChapter *)g_object_ref (chapter);
	self->who = g_strdup (who);
	self->car = g_strdup (car);
	lcy_chapter_take_over (chapter, who, car);
	/* the driver of the engine rests with a foot on the brake: two cannot drive */
	if (get_car (self) != NULL)
	{
		LrgComponent *driver = lrg_entity3d_get_component (get_car (self), LRG_TYPE_MOTOR_DRIVER_COMPONENT);

		if (driver != NULL)
			lrg_component_set_enabled (driver, FALSE);
	}
	actor = get_actor (self);
	if (actor != NULL)
	{
		lcy_session_set_mind (lcy_stage_get_session (stage), who, LCY_MIND_NONE);
		self->yaw = lcy_actor_get_yaw (actor) * 180.0f / (gfloat)G_PI;
	}
	return self;
}

gboolean
lcy_player_is_driving(
	LcyPlayer *self
){
	g_return_val_if_fail (LCY_IS_PLAYER (self), FALSE);

	return self->driving;
}

gboolean
lcy_player_has_glasses_up(
	LcyPlayer *self
){
	g_return_val_if_fail (LCY_IS_PLAYER (self), FALSE);

	return self->glasses;
}

const gchar *
lcy_player_get_hint(
	LcyPlayer *self
){
	g_return_val_if_fail (LCY_IS_PLAYER (self), NULL);

	return self->hint;
}

/* The nearest door of the level, at any depth. */
static void
find_door(
	LrgEntity3D  *entity,
	const gfloat *at,
	gfloat       *best,
	LrgEntity3D **found
){
	LrgComponent *door = lrg_entity3d_get_component (entity, LRG_TYPE_DOOR_COMPONENT);
	guint         i;

	if (door != NULL)
	{
		gfloat there[3];
		gfloat far;

		lrg_entity3d_get_world_position (entity, there);
		far = hypotf (there[0] - at[0], there[2] - at[2]);
		if (far < *best && fabsf (there[1] - at[1]) < 1.5f)
		{
			*best = far;
			*found = entity;
		}
	}
	for (i = 0; i < lrg_entity3d_get_n_children (entity); i++)
		find_door (lrg_entity3d_get_child (entity, i), at, best, found);
}

static gdouble
get_air(
	LrgEntity3D *car
){
	LrgComponent    *motor = lrg_entity3d_get_component (car, LRG_TYPE_MOTOR_VEHICLE_COMPONENT);
	LrgMotorVehicle *vehicle = motor != NULL ? lrg_motor_vehicle_component_get_vehicle (LRG_MOTOR_VEHICLE_COMPONENT (motor)) : NULL;

	return vehicle != NULL ? lrg_tire_get_pressure (lrg_motor_vehicle_get_tire (vehicle, 0, 0)) : FULL;
}

/* The nearest thing ahead of a car that stands firm and is upright: a trunk, a rock.
 * Somebody sees at a glance what rays have to feel for. */
static gboolean
find_hold(
	LcyPlayer   *self,
	LrgEntity3D *car,
	gfloat      *hold
){
	LrgDynamicsWorld *physics = lrg_world3d_get_physics (lcy_stage_get_world (self->stage));
	gfloat            at[3];
	gfloat            q[4];
	gfloat            ahead;
	gfloat            best = G_MAXFLOAT;
	gint              i;

	if (physics == NULL)
		return FALSE;
	lrg_entity3d_get_world_position (car, at);
	lrg_entity3d_get_world_rotation (car, q);
	ahead = atan2f (-2.0f * (q[0] * q[2] - q[3] * q[1]), 1.0f - 2.0f * (q[1] * q[1] + q[2] * q[2]));
	/* what touches the bumper is behind where the rays begin: no rope goes through it */
	for (i = -1; i <= 1; i++)
	{
		const gfloat        back[3] = { -cosf (ahead), 0.0f, sinf (ahead) };
		const gfloat        from[3] = { at[0] + (NOSE + 0.5f) * cosf (ahead) + 0.7f * (gfloat)i * sinf (ahead), at[1] + 0.9f,
		                                at[2] - (NOSE + 0.5f) * sinf (ahead) + 0.7f * (gfloat)i * cosf (ahead) };
		LrgRayHit           hit;
		LrgDynamicsBodyKind kind;

		if (lrg_dynamics_world_raycast (physics, from, back, 1.2f, LRG_PHYSICS_LAYERS_ALL, LRG_PHYSICS_NO_BODY, &hit)
		    && lrg_dynamics_world_get_body_kind (physics, hit.body, &kind, NULL) && kind == LRG_DYNAMICS_BODY_STATIC)
			return FALSE;
	}
	for (i = -45; i <= 45; i++)
	{
		const gfloat off = (gfloat)i * (gfloat)G_PI / 180.0f;
		const gfloat way[3] = { cosf (ahead + off), 0.03f, -sinf (ahead + off) };
		gfloat       from[3];
		gfloat       far;
		LrgRayHit           hit;
		LrgDynamicsBodyKind kind;

		from[0] = at[0] + NOSE * cosf (ahead);
		from[1] = at[1] + 0.9f;
		from[2] = at[2] - NOSE * sinf (ahead);
		if (!lrg_dynamics_world_raycast (physics, from, way, ROPE, LRG_PHYSICS_LAYERS_ALL, LRG_PHYSICS_NO_BODY, &hit))
			continue;
		/* not the ground, nor another car */
		if (hit.normal[1] > 0.5f || !lrg_dynamics_world_get_body_kind (physics, hit.body, &kind, NULL) || kind != LRG_DYNAMICS_BODY_STATIC)
			continue;
		far = hypotf (hit.point[0] - from[0], hit.point[2] - from[2]);
		/* straight ahead is better than near, and a rope needs some length */
		if (far < 3.0f || far * (1.0f + 2.0f * fabsf (off)) >= best)
			continue;
		best = far * (1.0f + 2.0f * fabsf (off));
		memcpy (hold, hit.point, 3 * sizeof (gfloat));
	}
	return best < G_MAXFLOAT;
}

static gboolean
is_hooked(
	LcyPlayer *self
){
	gboolean hooked = FALSE;

	if (self->winch != NULL)
		g_object_get (self->winch, "hooked", &hooked, NULL);
	return hooked;
}

/* Hooks the rope on ahead, or takes it off. */
static void
use_winch(
	LcyPlayer   *self,
	LrgEntity3D *car
){
	gfloat hold[3] = { 0.0f, 0.0f, 0.0f };

	if (is_hooked (self))
	{
		g_object_set (self->winch, "drive", 0.0f, "hooked", FALSE, NULL);
		return;
	}
	if (!find_hold (self, car, hold))
		return;
	if (self->winch == NULL)
	{
		g_autoptr(LrgEntity3D)  node = lrg_entity3d_new ();
		g_autoptr(LrgComponent) rope = LRG_COMPONENT (lrg_mesh_renderer_component_new ());

		lrg_entity3d_set_name (node, "Winch");
		lrg_entity3d_set_position_xyz (node, 3.06f, 0.82f, 0.0f);
		(void)lrg_entity3d_add_component (node, rope);
		self->winch = lrg_vehicle_winch_component_new ();
		g_object_set (self->winch, "rope-kind", LRG_TOW_LINE_KIND_SYNTHETIC, "radius", 0.006f, NULL);
		(void)lrg_entity3d_add_component (node, LRG_COMPONENT (self->winch));
		lrg_entity3d_add_child (car, node);
	}
	g_object_set (self->winch, "to-x", hold[0], "to-y", hold[1], "to-z", hold[2], "hooked", TRUE, NULL);
}

LrgVehicleWinchComponent *
lcy_player_get_winch(
	LcyPlayer *self
){
	g_return_val_if_fail (LCY_IS_PLAYER (self), NULL);

	return self->winch;
}

/* What there is to use, the most likely thing first. */
static void
look_for_use(
	LcyPlayer *self
){
	LcyActor    *actor = get_actor (self);
	LrgEntity3D *car = get_car (self);
	LcySession  *session = lcy_stage_get_session (self->stage);
	LcyLoot     *loot;
	const gchar *pad;
	gfloat       at[3];
	gfloat       there[3];
	gfloat       best = DOOR;
	gint         box;
	guint        i;

	self->use = USE_NOTHING;
	self->door = NULL;
	g_clear_pointer (&self->hint, g_free);
	if (actor == NULL || lcy_actor_is_down (actor))
		return;
	if (lcy_actor_get_car (actor) != NULL)
	{
		self->use = USE_GET_OUT;
		if (is_hooked (self))
			self->hint = g_strdup ("W  wind in     R  take the winch off");
		else if (self->stands > 2.5f)
			self->hint = g_strdup ("R  winch to what stands ahead     E  get out");
		else
			self->hint = g_strdup ("E  get out");
		return;
	}
	lcy_actor_get_position (actor, at);
	loot = lcy_session_get_loot (session);
	pad = lcy_session_find_keypad (session, at);
	if (pad != NULL && !lcy_keypad_is_open (lcy_session_get_keypad (session, pad)))
	{
		self->use = USE_KEYPAD;
		/* who has found the note reads it */
		self->hint = lcy_loot_count (loot, self->who, "note") > 0
		             ? g_strdup_printf ("0 - 9  type the code.  One of your notes says %s", lcy_keypad_get_code (lcy_session_get_keypad (session, pad)))
		             : g_strdup ("0 - 9  type the code.  You do not know it: somebody must have written it down");
		return;
	}
	box = lcy_loot_find_near (loot, at);
	for (i = 0; box >= 0 && i < lcy_loot_get_n_items (loot, (guint)box); i++)
	{
		gboolean taken = FALSE;

		(void)lcy_loot_get_item (loot, (guint)box, i, NULL, &taken);
		if (taken)
			continue;
		self->use = USE_SEARCH;
		self->hint = g_strdup_printf ("E  search: %s", lcy_loot_get_title (loot, (guint)box));
		return;
	}
	self->searching = FALSE;
	find_door (lrg_world3d_get_root (lcy_stage_get_world (self->stage)), at, &best, &self->door);
	if (self->door != NULL)
	{
		gboolean locked = FALSE;

		g_object_get (lrg_entity3d_get_component (self->door, LRG_TYPE_DOOR_COMPONENT), "locked", &locked, NULL);
		self->use = locked ? USE_NOTHING : USE_DOOR;
		self->hint = g_strdup (locked ? "locked" : "E  door");
		return;
	}
	if (car == NULL)
		return;
	lrg_entity3d_get_world_position (car, there);
	if (hypotf (there[0] - at[0], there[2] - at[2]) > CAR)
		return;
	if (lcy_loot_count (loot, self->who, "compressor") > 0 && get_air (car) < FULL - 20.0)
	{
		self->use = USE_AIR;
		self->hint = g_strdup_printf ("E  air up the tires (%.0f psi)", get_air (car) / 6.895);
		return;
	}
	self->use = USE_GET_IN;
	self->hint = g_strdup ("E  get in");
}

static void
do_use(
	LcyPlayer *self
){
	LcyActor         *actor = get_actor (self);
	LrgEntity3D      *car = get_car (self);
	LrgDoorComponent *door;
	gfloat            at[3];

	switch (self->use)
	{
	case USE_GET_OUT:
		lcy_actor_ride (actor, NULL, NULL, LCY_RIDE_CALMLY);
		self->yaw = lcy_actor_get_yaw (actor) * 180.0f / (gfloat)G_PI;
		self->pitch = 0.0f;
		self->cut = TRUE;
		break;
	case USE_GET_IN:
		lcy_actor_ride (actor, car, NULL, LCY_RIDE_CALMLY);
		self->pitch = 0.0f;
		self->cut = TRUE;
		break;
	case USE_SEARCH:
		self->searching = !self->searching;
		break;
	case USE_DOOR:
		door = LRG_DOOR_COMPONENT (lrg_entity3d_get_component (self->door, LRG_TYPE_DOOR_COMPONENT));
		if (lrg_door_component_get_openness (door) > 0.5)
			lrg_door_component_close (door);
		else
			(void)lrg_door_component_open (door);
		break;
	case USE_AIR:
		lrg_entity3d_get_world_position (car, at);
		lcy_stage_play (self->stage, "compressor", LCY_NOISE_COMPRESSOR, at);
		lcy_chapter_fill_tires (self->chapter, self->car, FULL, 9.0);
		break;
	case USE_NOTHING:
	case USE_KEYPAD:
	default:
		break;
	}
}

/* How far from @from something solid is, along @way, up to @most metres. */
static gfloat
measure(
	LcyPlayer    *self,
	const gfloat *from,
	const gfloat *way,
	gfloat        most
){
	LrgDynamicsWorld *physics = lrg_world3d_get_physics (lcy_stage_get_world (self->stage));
	LrgRayHit         hit;
	guint             own = LRG_PHYSICS_NO_BODY;

	if (physics == NULL || !lrg_dynamics_world_raycast (physics, from, way, most, LRG_PHYSICS_LAYERS_ALL, own, &hit))
		return most;
	return hit.fraction;
}

/* The eye behind the shoulder, and the way it looks. */
static void
find_eye(
	LcyPlayer *self,
	LcyActor  *actor,
	gfloat     delta,
	gfloat    *eye,
	gfloat    *way
){
	const gfloat yaw = self->yaw * (gfloat)G_PI / 180.0f;
	const gfloat pitch = self->pitch * (gfloat)G_PI / 180.0f;
	const gfloat want = self->aims ? 1.15f : 2.5f;
	const gfloat side = self->aims ? 0.42f : 0.48f;
	gfloat       behind[3];
	gfloat       from[3];
	gfloat       free_;
	guint        i;

	way[0] = cosf (yaw) * cosf (pitch);
	way[1] = sinf (pitch);
	way[2] = -sinf (yaw) * cosf (pitch);
	lcy_actor_get_eye (actor, from);
	if (self->glasses)
	{
		memcpy (eye, from, 3 * sizeof (gfloat));
		return;
	}
	/* out to the right first, and then back: as far as there is room */
	behind[0] = sinf (yaw);
	behind[1] = 0.0f;
	behind[2] = cosf (yaw);
	free_ = MAX (measure (self, from, behind, side + 0.2f) - 0.2f, 0.0f);
	for (i = 0; i < 3; i++)
	{
		from[i] += behind[i] * free_;
		behind[i] = -way[i];
	}
	free_ = MAX (MIN (measure (self, from, behind, want + 0.25f) - 0.25f, want), 0.15f);
	/* in at once, out slowly */
	self->back = free_ < self->back ? free_ : self->back + CLAMP (free_ - self->back, 0.0f, 4.0f * delta);
	for (i = 0; i < 3; i++)
		eye[i] = from[i] + behind[i] * self->back;
}

/* Who looks over a shoulder in a field of corn looks at leaves: what stands between the eye
 * and them is pushed aside.  Mostly that is the way they came, which is trodden already. */
static void
clear_view(
	LcyPlayer    *self,
	LcyActor     *actor,
	const gfloat *eye
){
	LrgEntity3D  *land = lrg_world3d_find_by_name (lcy_stage_get_world (self->stage), "Land");
	LrgComponent *landscape = land != NULL ? lrg_entity3d_get_component (land, LRG_TYPE_LANDSCAPE_COMPONENT) : NULL;
	gfloat        feet[3];
	guint         i;

	if (landscape == NULL || self->glasses)
		return;
	lcy_actor_get_position (actor, feet);
	for (i = 1; i <= 3; i++)
	{
		const gfloat part = (gfloat)i / 3.0f;
		const gfloat at[3] = { feet[0] + (eye[0] - feet[0]) * part, feet[1], feet[2] + (eye[2] - feet[2]) * part };

		lrg_landscape_component_brush (LRG_LANDSCAPE_COMPONENT (landscape), at, 0.35f, 2.0f);
	}
}

static void
go_on_foot(
	LcyPlayer     *self,
	LcyActor      *actor,
	const LcyKeys *keys,
	gfloat         delta
){
	LcySession   *session = lcy_stage_get_session (self->stage);
	LcyWalkIntent want;
	const gfloat  yaw = self->yaw * (gfloat)G_PI / 180.0f;
	gfloat        size;
	gfloat        pace;
	gfloat        eye[3];
	gfloat        way[3];
	gfloat        far;
	guint         i;

	memset (&want, 0, sizeof want);
	self->aims = (keys->aim || keys->fire) && !self->glasses;
	size = hypotf (keys->right, keys->ahead);
	if (size > 0.1f)
	{
		/* nobody runs backwards, nor with a gun at their cheek */
		pace = keys->low ? SNEAKS : self->aims ? WALKS : keys->run && keys->ahead > 0.3f ? RUNS : keys->ahead < -0.3f ? WALKS : JOGS;
		pace /= MAX (size, 1.0f);
		want.move[0] = pace * (keys->ahead * cosf (yaw) + keys->right * sinf (yaw));
		want.move[1] = pace * (-keys->ahead * sinf (yaw) + keys->right * cosf (yaw));
		self->searching = FALSE;
	}
	want.low = keys->low;
	want.searches = self->searching;
	want.lights = self->light;
	want.aims = self->aims;
	want.fires = keys->fire;
	/* what is in the middle of the picture is what they look and shoot at */
	find_eye (self, actor, delta, eye, way);
	clear_view (self, actor, eye);
	far = measure (self, eye, way, 90.0f);
	for (i = 0; i < 3; i++)
		want.look[i] = eye[i] + way[i] * MAX (far, self->back + 1.5f);
	want.looks = self->aims || self->glasses || (self->light && size < 0.1f) || self->use == USE_KEYPAD;
	if (self->use == USE_KEYPAD)
	{
		want.points = TRUE;
		if (keys->digit != '\0')
		{
			const gchar       typed[2] = { keys->digit, '\0' };
			gfloat            at[3];

			lcy_actor_get_position (actor, at);
			(void)lcy_session_type (session, self->who, lcy_session_find_keypad (session, at), typed);
		}
	}
	lcy_session_set_intent (session, self->who, &want);
}

void
lcy_player_step(
	LcyPlayer     *self,
	const LcyKeys *keys,
	gfloat         delta
){
	LcyActor    *actor;
	LrgEntity3D *car;

	g_return_if_fail (LCY_IS_PLAYER (self) && keys != NULL);

	actor = get_actor (self);
	car = get_car (self);
	self->driving = car != NULL && (actor == NULL || (lcy_actor_get_car (actor) == car && lcy_actor_is_seated (actor)));
	self->glasses = keys->glasses && !self->driving;
	self->yaw -= keys->turn * (self->glasses ? 0.25f : 1.0f);
	self->pitch = CLAMP (self->pitch + keys->tilt * (self->glasses ? 0.25f : 1.0f), -65.0f, 60.0f);
	look_for_use (self);
	if (keys->use)
		do_use (self);
	if (self->driving)
	{
		LcyDriveIntent drive;

		if (keys->lamp)
		{
			self->bar = !self->bar;
			(void)lcy_stage_light_all (self->stage, self->car, "light-bar", self->bar);
			(void)lcy_stage_light_all (self->stage, self->car, "pod-", self->bar);
		}
		if (keys->winch)
			use_winch (self, car);
		if (is_hooked (self))
			g_object_set (self->winch, "drive", keys->ahead > 0.1f ? 1.0f : keys->ahead < -0.1f ? -1.0f : 0.0f, NULL);
		{
			gfloat at[3];

			lrg_entity3d_get_world_position (car, at);
			self->stands = keys->ahead > 0.5f && hypotf (at[0] - self->was[0], at[2] - self->was[1]) < 0.25f * delta ? self->stands + delta : keys->ahead == 0.0f ? self->stands : 0.0f;
			self->was[0] = at[0];
			self->was[1] = at[2];
		}
		drive.ahead = keys->ahead;
		drive.steer = keys->right;
		drive.hand_brake = keys->low;
		drive.slow = keys->run;
		(void)lcy_drive (car, &drive, delta);
		/* the view comes back behind the car by itself */
		self->yaw *= 1.0f - MIN (0.7f * delta, 1.0f) * (keys->turn == 0.0f ? 1.0f : 0.0f);
		return;
	}
	if (car != NULL && actor != NULL)
	{
		/* a car without anybody in it stands */
		const LcyDriveIntent stands = { 0.0f, 0.0f, TRUE, FALSE };

		(void)lcy_drive (car, &stands, delta);
	}
	if (keys->lamp)
		self->light = !self->light;
	if (actor != NULL && !lcy_actor_is_down (actor))
		go_on_foot (self, actor, keys, delta);
}

void
lcy_player_look(
	LcyPlayer *self,
	LcyView   *view
){
	LcyActor *actor;
	gfloat    way[3];
	guint     i;

	g_return_if_fail (LCY_IS_PLAYER (self) && view != NULL);

	actor = get_actor (self);
	view->cut = self->cut;
	self->cut = FALSE;
	if (self->driving || actor == NULL)
	{
		LrgEntity3D *car = get_car (self);
		gfloat       at[3];
		gfloat       q[4];
		gfloat       ahead;
		gfloat       yaw;

		if (car == NULL)
			return;
		lrg_entity3d_get_world_position (car, at);
		lrg_entity3d_get_world_rotation (car, q);
		ahead = atan2f (-2.0f * (q[0] * q[2] - q[3] * q[1]), 1.0f - 2.0f * (q[1] * q[1] + q[2] * q[2]));
		if (!self->begun || view->cut)
		{
			self->heading = ahead;
			self->yaw = 0.0f;
			self->begun = TRUE;
		}
		self->heading += 0.05f * remainderf (ahead - self->heading, 2.0f * (gfloat)G_PI);
		yaw = self->heading + self->yaw * (gfloat)G_PI / 180.0f;
		view->eye[0] = at[0] - 8.2f * cosf (yaw);
		view->eye[1] = at[1] + 3.3f - 3.0f * sinf (self->pitch * (gfloat)G_PI / 180.0f);
		view->eye[2] = at[2] + 8.2f * sinf (yaw);
		view->target[0] = at[0] + 3.0f * cosf (yaw);
		view->target[1] = at[1] + 1.3f;
		view->target[2] = at[2] - 3.0f * sinf (yaw);
		view->fov = 50.0f;
		return;
	}
	find_eye (self, actor, LCY_STEP, view->eye, way);
	for (i = 0; i < 3; i++)
		view->target[i] = view->eye[i] + 10.0f * way[i];
	view->fov = self->glasses ? 8.0f : self->aims ? 44.0f : 58.0f;
}
