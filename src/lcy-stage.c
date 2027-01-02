/* lcy-stage.c - a level with what draws it and what is heard of it
 *
 * Copyright 2027 Zach Podbielniak
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "lcy-stage.h"

#include <math.h>
#include <raylib.h>
#include <rlgl.h>

/* m away that somebody is understood well */
#define NEAR_ENOUGH (0.6f)
/* dB of a radio that is turned up over an engine, 1 m away, for a sample of 1 */
#define RADIO_LEVEL (106.0f)

/* Something that is heard until it stops. */
typedef struct
{
	GObject  *noise;            /* an LcyNoise or an LcyVoice */
	guint     id;
	gchar    *who;              /* NULL for what nobody says */
	gboolean  radio;
} Voice;

struct _LcyStage
{
	GObject             parent_instance;

	gchar              *data;        /* folder of the game */
	LrgWorld3D         *world;
	LrgWorld3DRenderer *renderer;    /* NULL when nobody looks */
	LrgEntity3D        *ears;
	LcySession *session;
	gfloat      rings;          /* dB, as the level has it */
	gboolean    knows_ears;
	GHashTable *voices;         /* names to Voice */
	guint       steps;
	guint       snaps;
};

G_DEFINE_FINAL_TYPE (LcyStage, lcy_stage, G_TYPE_OBJECT)

static void
lcy_stage_dispose(
	GObject *object
){
	LcyStage *self;

	self = LCY_STAGE (object);
	/* what it drew with belongs to the window, which goes after this */
	if (self->renderer != NULL)
		lrg_world3d_renderer_release (self->renderer);
	g_clear_object (&self->renderer);
	g_clear_object (&self->ears);
	g_clear_pointer (&self->voices, g_hash_table_unref);
	g_clear_object (&self->session);
	g_clear_object (&self->world);
	G_OBJECT_CLASS (lcy_stage_parent_class)->dispose (object);
}

static void
lcy_stage_finalize(
	GObject *object
){
	g_free (LCY_STAGE (object)->data);
	G_OBJECT_CLASS (lcy_stage_parent_class)->finalize (object);
}

static void
lcy_stage_class_init(
	LcyStageClass *klass
){
	G_OBJECT_CLASS (klass)->dispose = lcy_stage_dispose;
	G_OBJECT_CLASS (klass)->finalize = lcy_stage_finalize;
}

static void
lcy_stage_init(
	LcyStage *self
){
	(void)self;
}

/* A folder that has @inside in it, or NULL. */
static gchar *
try_folder(
	const gchar *folder,
	const gchar *inside
){
	g_autofree gchar *path = NULL;

	if (folder == NULL)
		return NULL;
	path = g_build_filename (folder, inside, NULL);
	return g_file_test (path, G_FILE_TEST_IS_DIR) ? g_canonicalize_filename (folder, NULL) : NULL;
}

gchar *
lcy_data_folder(
	void
){
	g_autofree gchar *program = NULL;
	g_autofree gchar *folder = NULL;
	g_autofree gchar *beside = NULL;
	gchar            *found;

	/* what somebody says, then the checkout that the program was built in (build/release/), then the system */
	found = try_folder (g_getenv ("LIBRECOUNTY_DATA"), "levels");
	if (found != NULL)
		return found;
	program = g_file_read_link ("/proc/self/exe", NULL);
	if (program != NULL)
	{
		folder = g_path_get_dirname (program);
		beside = g_build_filename (folder, "..", "..", "data", NULL);
		found = try_folder (beside, "levels");
		if (found == NULL)
		{
			/* tests are one folder deeper */
			g_free (beside);
			beside = g_build_filename (folder, "..", "..", "..", "data", NULL);
			found = try_folder (beside, "levels");
		}
	}
	return found != NULL ? found : try_folder (LCY_DATADIR, "levels");
}

/* The data of the engine, with the vehicles and guns that levels name. */
static gchar *
engine_folder(
	const gchar *data
){
	g_autofree gchar *checkout = NULL;
	gchar            *found;

	checkout = g_build_filename (data, "..", "deps", "libregnum", "data", NULL);
	found = try_folder (checkout, "vehicles");
	return found != NULL ? found : try_folder ("/usr/local/share/libregnum", "vehicles");
}

/* Takes everything out of a level that is only seen: making the meshes takes a minute. */
static void
strip_looks(
	LrgNode *node
){
	GPtrArray *children;
	guint      i;

	children = lrg_node_get_children (node);
	if (lrg_node_get_visual (node) != NULL && lrg_node_visual_get_kind (lrg_node_get_visual (node)) != LRG_NODE_VISUAL_PRIMITIVE)
		lrg_node_set_visual (node, NULL);
	for (i = 0; children != NULL && i < children->len; i++)
		strip_looks ((LrgNode *)g_ptr_array_index (children, i));
}

/* A limb of a tree broke. */
static void
on_snapped(
	LrgLandscapeComponent *land,
	gdouble                x,
	gdouble                y,
	gdouble                z,
	gdouble                radius,
	gpointer               user_data
){
	LcyStage         *self = LCY_STAGE (user_data);
	const gfloat      at[3] = { (gfloat)x, (gfloat)y, (gfloat)z };
	g_autofree gchar *name = NULL;

	(void)land;
	g_debug ("a limb breaks at %.1f %.1f %.1f, %.0f mm thick", x, y, z, 2000.0 * radius);
	/* a few at a time; a bush that is run over is one noise */
	name = g_strdup_printf ("snap %u", self->snaps++ % 4u);
	lcy_stage_play (self, name, LCY_NOISE_SNAP, at);
}

LcyStage *
lcy_stage_new(
	const gchar  *level_name,
	gboolean      draws,
	GError      **error
){
	g_autoptr(LcyStage)           self = NULL;
	g_autoptr(LrgLevelSerializer) serializer = NULL;
	g_autoptr(LrgLevel)           level = NULL;
	g_autofree gchar             *path = NULL;
	g_autofree gchar             *engine = NULL;
	g_autofree gchar             *cars = NULL, *materials = NULL;
	g_autofree gchar *guns = NULL;
	LrgAssetManager              *assets;

	self = (LcyStage *)g_object_new (LCY_TYPE_STAGE, NULL);
	self->data = lcy_data_folder ();
	if (self->data == NULL)
	{
		g_set_error_literal (error, G_FILE_ERROR, G_FILE_ERROR_NOENT, "no data folder here; name it with LIBRECOUNTY_DATA");
		return NULL;
	}
	engine = engine_folder (self->data);
	if (engine == NULL)
	{
		g_set_error_literal (error, G_FILE_ERROR, G_FILE_ERROR_NOENT, "the data of libregnum is not here");
		return NULL;
	}
	/* vehicles are looked for by their names alone, in this path: those of the game win */
	cars = g_strdup_printf ("%s/vehicles%c%s/vehicles", self->data, G_SEARCHPATH_SEPARATOR, engine);
	(void)g_setenv ("LRG_VEHICLE_PATH", cars, FALSE);
	guns = g_strdup_printf ("%s/firearms%c%s/firearms", self->data, G_SEARCHPATH_SEPARATOR, engine);
	(void)g_setenv ("LRG_FIREARM_PATH", guns, FALSE);
	/* and hair, hats and what things are made of beside those materials */
	materials = g_build_filename (engine, "materials", NULL);
	(void)g_setenv ("LRG_MATERIAL_PATH", materials, FALSE);
	if (!lrg_engine_startup (lrg_engine_get_default (), error))
		return NULL;
	assets = lrg_engine_get_asset_manager (lrg_engine_get_default ());
	lrg_asset_manager_add_search_path (assets, self->data);
	lrg_asset_manager_add_search_path (assets, engine);

	serializer = lrg_level_serializer_new ();
	lrg_level_serializer_set_asset_manager (serializer, assets);
	path = g_build_filename (self->data, level_name, NULL);
	level = lrg_level_serializer_load_from_file (serializer, path, error);
	if (level == NULL)
		return NULL;
	if (!draws)
	{
		lrg_level_set_environment (level, NULL);
		strip_looks (lrg_level_get_root (level));
	}
	self->world = lrg_world3d_new ();
	if (!lrg_level_instantiate_3d_with_base_dir (level, self->world, lrg_engine_get_default (), self->data, error))
		return NULL;
	{
		LrgEntity3D  *land = lrg_world3d_find_by_name (self->world, "Land");
		LrgComponent *landscape = land != NULL ? lrg_entity3d_get_component (land, LRG_TYPE_LANDSCAPE_COMPONENT) : NULL;

		if (landscape != NULL)
			(void)g_signal_connect_object (landscape, "snapped", G_CALLBACK (on_snapped), self, (GConnectFlags)0);
	}
	(void)lrg_world3d_ensure_physics (self->world);

	self->ears = lrg_entity3d_new ();
	lrg_entity3d_set_name (self->ears, "Ears");
	lrg_world3d_add_entity (self->world, self->ears);
	lrg_world3d_set_audio_listener (self->world, self->ears);

	if (draws)
	{
		self->renderer = lrg_world3d_renderer_new ();
		lrg_world3d_renderer_set_base_dir (self->renderer, self->data);
		/* head lamps and torches cast shadows; the engine gives no light of theirs a map by itself */
		lrg_shadow_renderer_set_spots (lrg_world3d_renderer_get_shadow_renderer (self->renderer), 1024, 4, 60.0f);
	}
	return (LcyStage *)g_steal_pointer (&self);
}

LrgWorld3D *
lcy_stage_get_world(
	LcyStage *self
){
	g_return_val_if_fail (LCY_IS_STAGE (self), NULL);
	return self->world;
}

LrgWorld3DRenderer *
lcy_stage_get_renderer(
	LcyStage *self
){
	g_return_val_if_fail (LCY_IS_STAGE (self), NULL);
	return self->renderer;
}

static void
on_door(
	LcyActor *actor,
	gboolean  opens,
	gpointer  user_data
){
	g_autofree gchar *name = NULL;
	gfloat            at[3];

	lcy_actor_get_position (actor, at);
	at[1] += 1.1f;
	name = g_strconcat ("door ", lcy_actor_get_name (actor), NULL);
	lcy_stage_play (LCY_STAGE (user_data), name, opens ? LCY_NOISE_LATCH : LCY_NOISE_SLAM, at);
}

void
lcy_stage_set_session(
	LcyStage   *self,
	LcySession *session
){
	guint i;

	g_return_if_fail (LCY_IS_STAGE (self));

	if (!g_set_object (&self->session, session) || session == NULL)
		return;
	for (i = 0; i < lcy_session_get_n_actors (session); i++)
		(void)g_signal_connect_object (lcy_session_get_nth (session, i), "door", G_CALLBACK (on_door), self, (GConnectFlags)0);
}

LcySession *
lcy_stage_get_session(
	LcyStage *self
){
	g_return_val_if_fail (LCY_IS_STAGE (self), NULL);

	return self->session;
}

static LrgAirSoundComponent *
find_air(
	LcyStage *self
){
	LrgEntity3D *air;

	air = lrg_world3d_find_by_name (self->world, "Air");
	return air != NULL ? (LrgAirSoundComponent *)lrg_entity3d_get_component (air, LRG_TYPE_AIR_SOUND_COMPONENT) : NULL;
}

static LrgAirSound *
find_sound(
	LcyStage *self
){
	LrgAirSoundComponent *air = find_air (self);

	return air != NULL && lrg_component_get_enabled (LRG_COMPONENT (air)) ? lrg_air_sound_component_get_sound (air) : NULL;
}

static void
voice_free(
	gpointer data
){
	g_object_unref (((Voice *)data)->noise);
	g_free (((Voice *)data)->who);
	g_free (data);
}

void
lcy_stage_stop(
	LcyStage    *self,
	const gchar *name
){
	Voice *voice;

	g_return_if_fail (LCY_IS_STAGE (self));

	voice = self->voices != NULL ? (Voice *)g_hash_table_lookup (self->voices, name) : NULL;
	if (voice == NULL)
		return;
	if (find_sound (self) != NULL)
		lrg_air_sound_stop (find_sound (self), voice->id);
	g_hash_table_remove (self->voices, name);
}

void
lcy_stage_play(
	LcyStage     *self,
	const gchar  *name,
	LcyNoiseKind  kind,
	const gfloat *at
){
	LrgAirSound *sound;
	Voice       *voice;

	g_return_if_fail (LCY_IS_STAGE (self) && name != NULL);

	lcy_stage_stop (self, name);
	sound = find_sound (self);
	if (sound == NULL)
		return;
	if (self->voices == NULL)
		self->voices = g_hash_table_new_full (g_str_hash, g_str_equal, g_free, voice_free);
	voice = g_new0 (Voice, 1);
	voice->noise = G_OBJECT (lcy_noise_new (kind, g_str_hash (name)));
	voice->id = lrg_air_sound_play_source (sound, LRG_AUDIO_SOURCE (voice->noise), lcy_noise_get_level (kind), at);
	g_hash_table_insert (self->voices, g_strdup (name), voice);
}

/* Where what somebody says comes from: their mouth, or a radio on the dashboard. */
static void
find_mouth(
	LcyStage    *self,
	const gchar *who,
	gboolean     radio,
	gfloat      *out
){
	LrgEntity3D  *entity = lrg_world3d_find_by_name (self->world, who);
	LrgComponent *person = entity != NULL ? lrg_entity3d_get_component (entity, LRG_TYPE_PERSON_COMPONENT) : NULL;

	lrg_entity3d_get_position (self->ears, out);
	out[1] -= 0.4f;
	if (radio || person == NULL || !lrg_person_component_get_bone_position (LRG_PERSON_COMPONENT (person), "jaw", out))
	{
		gfloat m[16];

		/* an arm's length before whoever listens */
		lrg_entity3d_get_world_matrix (self->ears, m);
		out[0] -= 0.8f * m[8];
		out[2] -= 0.8f * m[10];
		return;
	}
	{
		gfloat       ear[3];
		gfloat       away = 0.0f;
		guint        k;

		/* nobody hears themselves from nowhere */
		lrg_entity3d_get_position (self->ears, ear);
		for (k = 0; k < 3; k++)
			away += (out[k] - ear[k]) * (out[k] - ear[k]);
		if (away < 0.25f)
			out[1] -= 0.45f;
		/* who is meant to be understood has a microphone: from further away they come from
		 * there, and not as much quieter and as lost among the walls as they would be */
		away = sqrtf (away);
		for (k = 0; k < 3 && away > NEAR_ENOUGH; k++)
			out[k] = ear[k] + (out[k] - ear[k]) * (NEAR_ENOUGH + 0.07f * (away - NEAR_ENOUGH)) / away;
	}
}

void
lcy_stage_say(
	LcyStage    *self,
	const gchar *who,
	const gchar *says,
	LcyVoice    *voice,
	LcyMood      mood,
	gboolean     radio,
	gdouble      seconds
){
	LrgEntity3D      *entity;
	LrgComponent     *person;
	LrgAirSound      *sound;
	Voice            *plays;
	g_autofree gchar *name = NULL;
	gfloat            at[3];

	g_return_if_fail (LCY_IS_STAGE (self) && who != NULL && says != NULL);

	entity = lrg_world3d_find_by_name (self->world, who);
	person = entity != NULL ? lrg_entity3d_get_component (entity, LRG_TYPE_PERSON_COMPONENT) : NULL;
	if (person != NULL)
		lrg_person_component_speak (LRG_PERSON_COMPONENT (person), says, (gfloat)seconds);
	name = g_strconcat ("says ", who, NULL);
	lcy_stage_stop (self, name);
	sound = find_sound (self);
	if (voice == NULL || sound == NULL)
		return;
	if (self->voices == NULL)
		self->voices = g_hash_table_new_full (g_str_hash, g_str_equal, g_free, voice_free);
	lcy_voice_set_radio (voice, radio);
	lrg_audio_source_reset (LRG_AUDIO_SOURCE (voice));
	find_mouth (self, who, radio, at);
	plays = g_new0 (Voice, 1);
	plays->noise = G_OBJECT (g_object_ref (voice));
	plays->who = g_strdup (who);
	plays->radio = radio;
	plays->id = lrg_air_sound_play_source (sound, LRG_AUDIO_SOURCE (voice), radio ? RADIO_LEVEL : lcy_voice_get_level (mood), at);
	g_hash_table_insert (self->voices, (gchar *)g_steal_pointer (&name), plays);
}

/* What is said stays with who says it. */
static void
follow_mouths(
	LcyStage *self
){
	LrgAirSound   *sound = find_sound (self);
	GHashTableIter iter;
	gpointer       value;

	if (sound == NULL || self->voices == NULL)
		return;
	g_hash_table_iter_init (&iter, self->voices);
	while (g_hash_table_iter_next (&iter, NULL, &value))
	{
		const Voice *voice = (const Voice *)value;
		gfloat       at[3];

		if (voice->who == NULL)
			continue;
		find_mouth (self, voice->who, voice->radio, at);
		lrg_air_sound_move (sound, voice->id, at, NULL);
	}
}

/* The infected that are awake are heard, and wind is there all the time. */
static void
let_people_be_heard(
	LcyStage *self
){
	LrgAirSound *sound = find_sound (self);
	gfloat       above[3] = { 0.0f, 0.0f, 0.0f };
	Voice       *wind;
	guint        i;

	if (sound == NULL)
		return;
	/* it blows everywhere: whoever listens has it in the trees beside them */
	lrg_entity3d_get_position (self->ears, above);
	above[0] += 4.0f;
	above[1] = 7.0f;
	above[2] += 3.0f;
	wind = self->voices != NULL ? (Voice *)g_hash_table_lookup (self->voices, "wind") : NULL;
	if (wind == NULL)
		lcy_stage_play (self, "wind", LCY_NOISE_WIND, above);
	else
		lrg_air_sound_move (sound, wind->id, above, NULL);
	for (i = 0; self->session != NULL && i < lcy_session_get_n_actors (self->session); i++)
	{
		LcyActor         *actor = lcy_session_get_nth (self->session, i);
		const gboolean    snarls = lcy_session_is_awake (self->session, i) && !lcy_actor_is_down (actor);
		g_autofree gchar *name = NULL;
		Voice            *voice;
		gfloat            at[3];

		name = g_strconcat ("snarl ", lcy_actor_get_name (actor), NULL);
		voice = (Voice *)g_hash_table_lookup (self->voices, name);
		if (!snarls)
		{
			if (voice != NULL)
				lcy_stage_stop (self, name);
			continue;
		}
		lcy_actor_get_eye (actor, at);
		if (voice == NULL)
			lcy_stage_play (self, name, LCY_NOISE_SNARL, at);
		else
		{
			lrg_air_sound_move (sound, voice->id, at, NULL);
			lcy_noise_set_force (LCY_NOISE (voice->noise), 0.25f + 0.17f * lcy_actor_get_speed (actor));
		}
	}
}


/* People have no bodies of their own in the physics of a level: corn and bushes are told
 * of them. */
static void
part_the_corn(
	LcyStage *self
){
	LrgEntity3D  *land = lrg_world3d_find_by_name (self->world, "Land");
	LrgComponent *landscape = land != NULL ? lrg_entity3d_get_component (land, LRG_TYPE_LANDSCAPE_COMPONENT) : NULL;
	guint         i;

	for (i = 0; landscape != NULL && i < lcy_session_get_n_actors (self->session); i++)
	{
		LcyActor *actor = lcy_session_get_nth (self->session, i);
		gfloat    at[3];

		if (lcy_actor_is_down (actor) || lcy_actor_get_car (actor) != NULL || lcy_actor_get_speed (actor) < 0.05f)
			continue;
		lcy_actor_get_position (actor, at);
		lrg_landscape_component_brush (LRG_LANDSCAPE_COMPONENT (landscape), at, 0.27f, 1.7f);
	}
}

void
lcy_stage_step(
	LcyStage *self
){
	g_return_if_fail (LCY_IS_STAGE (self));

	if (self->session != NULL)
	{
		lcy_session_step (self->session, LCY_STEP);
		part_the_corn (self);
	}
	lrg_world3d_step (self->world, LCY_STEP);
	if (self->steps++ % 3u == 0)
	{
		let_people_be_heard (self);
		follow_mouths (self);
	}
}

void
lcy_stage_listen(
	LcyStage     *self,
	const gfloat *at,
	const gfloat *toward
){
	gfloat way[3];
	gfloat turn[3];

	g_return_if_fail (LCY_IS_STAGE (self));
	way[0] = toward[0] - at[0];
	way[1] = toward[1] - at[1];
	way[2] = toward[2] - at[2];
	turn[0] = atan2f (way[1], hypotf (way[0], way[2]));
	turn[1] = atan2f (-way[0], -way[2]);
	turn[2] = 0.0f;
	lrg_entity3d_set_position (self->ears, at);
	lrg_entity3d_set_rotation_euler (self->ears, turn);
}


void
lcy_stage_set_ears(
	LcyStage *self,
	gfloat    hearing,
	gfloat    ringing,
	gboolean  muffs
){
	LrgAirSoundComponent *air;

	g_return_if_fail (LCY_IS_STAGE (self));

	air = find_air (self);
	if (air == NULL)
		return;
	if (!self->knows_ears)
	{
		g_object_get (air, "ringing", &self->rings, NULL);
		self->knows_ears = TRUE;
	}
	g_object_set (air, "hearing", hearing, "ringing", ringing > 0.0f ? CLAMP (self->rings + 20.0f * log10f (ringing), -100.0f, 60.0f) : -100.0f,
	              "protection", muffs ? 27.0f : 0.0f, "passes", muffs ? 82.0f : 0.0f, NULL);
}

gfloat
lcy_stage_get_hearing_loss(
	LcyStage *self
){
	LrgAirSoundComponent *air;

	g_return_val_if_fail (LCY_IS_STAGE (self), 0.0f);

	air = find_air (self);
	return air != NULL ? CLAMP ((gfloat)lrg_air_sound_component_get_threshold_shift (air) / 45.0f, 0.0f, 1.0f) : 0.0f;
}

void
lcy_stage_draw(
	LcyStage         *self,
	const LcyView    *view,
	GrlRenderTexture *on,
	gint              width,
	gint              height
){
	g_autoptr(LrgCamera3D) camera = NULL;

	g_return_if_fail (LCY_IS_STAGE (self) && self->renderer != NULL);
	camera = lrg_camera3d_new ();
	lrg_camera3d_set_position_xyz (camera, view->eye[0], view->eye[1], view->eye[2]);
	lrg_camera3d_set_target_xyz (camera, view->target[0], view->target[1], view->target[2]);
	lrg_camera3d_set_fovy (camera, view->fov);
	/* nothing of the picture before goes on over a cut, least of all how bright it was */
	if (view->cut)
		lrg_world3d_renderer_reset_history (self->renderer);
	lrg_world3d_renderer_render (self->renderer, self->world, camera, on, on != NULL ? 0 : width, on != NULL ? 0 : height);
	rlDrawRenderBatchActive ();
}

/* Switches lamps of an entity and of all below it. */
static guint
light_below(
	LrgEntity3D *entity,
	const gchar *prefix,
	gboolean     on
){
	LrgComponent *lamp;
	const gchar  *name;
	guint         count;
	guint         i;

	count = 0;
	name = lrg_entity3d_get_name (entity);
	lamp = lrg_entity3d_get_component (entity, LRG_TYPE_LAMP_COMPONENT);
	if (lamp != NULL && name != NULL && g_str_has_prefix (name, prefix))
	{
		g_object_set (lamp, "on", on, NULL);
		count++;
	}
	/* a light without a switch of its own */
	else if (lamp == NULL && name != NULL && g_str_has_prefix (name, prefix) && lrg_entity3d_get_component (entity, LRG_TYPE_LIGHT_COMPONENT) != NULL)
	{
		lrg_component_set_enabled (lrg_entity3d_get_component (entity, LRG_TYPE_LIGHT_COMPONENT), on);
		count++;
	}
	for (i = 0; i < lrg_entity3d_get_n_children (entity); i++)
		count += light_below (lrg_entity3d_get_child (entity, i), prefix, on);
	return count;
}

guint
lcy_stage_light_all(
	LcyStage    *self,
	const gchar *below,
	const gchar *prefix,
	gboolean     on
){
	LrgEntity3D *entity;

	g_return_val_if_fail (LCY_IS_STAGE (self), 0);
	entity = lrg_world3d_find_by_name (self->world, below);
	return entity != NULL ? light_below (entity, prefix, on) : 0;
}
