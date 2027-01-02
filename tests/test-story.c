/* test-story.c - the chapters of the demo come to the end they are meant to have
 *
 * Copyright 2027 Zach Podbielniak
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include <string.h>

#include "../src/lcy-chapter.h"
#include "../src/lcy-config.h"

/* Plays a chapter to @until seconds, without pictures and without its sound. */
static LcyStage *
play(
	const gchar *name,
	gdouble      until
){
	g_autoptr(LcyConfig)  config = NULL;
	g_autoptr(LcyChapter) chapter = NULL;
	g_autoptr(LcyStage)   stage = NULL;
	g_autoptr(GError)     error = NULL;
	g_autofree gchar     *data = NULL;
	g_autofree gchar     *file = NULL;
	g_autofree gchar     *path = NULL;
	g_autofree gchar     *shipped = NULL;
	g_autofree gchar     *text = NULL;
	LrgEntity3D          *air;
	guint                 i;

	data = lcy_data_folder ();
	file = g_strconcat (name, ".chapter.yaml", NULL);
	path = g_build_filename (data, "chapters", file, NULL);
	shipped = g_build_filename (data, "librecounty.yaml", NULL);
	g_assert_true (g_file_get_contents (shipped, &text, NULL, &error));
	config = lcy_config_new_from_data (text, "librecounty.yaml", &error);
	g_assert_no_error (error);
	chapter = lcy_chapter_new_from_file (path, &error);
	g_assert_no_error (error);
	stage = lcy_stage_new (lcy_chapter_get_level (chapter), FALSE, &error);
	g_assert_no_error (error);
	g_assert_true (lcy_chapter_populate (chapter, stage, lcy_config_get_rules (config), 7, &error));
	air = lrg_world3d_find_by_name (lcy_stage_get_world (stage), "Air");
	if (air != NULL)
		lrg_world3d_remove_entity (lcy_stage_get_world (stage), air);
	for (i = 0; i < (guint)(until * 60.0); i++)
	{
		if (i > 0 && !lcy_chapter_play (chapter, stage, i == 1 ? 0.0 : i / 60.0, (i + 1) / 60.0, &error))
			g_error ("%s", error->message);
		lcy_stage_step (stage);
	}
	return (LcyStage *)g_steal_pointer (&stage);
}

static gdouble
get_air(
	LcyStage    *stage,
	const gchar *car
){
	LrgComponent *motor;

	motor = lrg_entity3d_get_component (lrg_world3d_find_by_name (lcy_stage_get_world (stage), car), LRG_TYPE_MOTOR_VEHICLE_COMPONENT);
	return lrg_tire_get_pressure (lrg_motor_vehicle_get_tire (lrg_motor_vehicle_component_get_vehicle (LRG_MOTOR_VEHICLE_COMPONENT (motor)), 0, 0));
}

/* They come on soft tires, get out, and nothing that was there is left standing. */
static void
test_station(
	void
){
	g_autoptr(LcyStage) stage = NULL;
	LcySession         *session;

	stage = play ("station", 55.0);
	session = lcy_stage_get_session (stage);
	g_test_message ("%u infected and %u wayfarers stand; %.0f kPa", lcy_session_count (session, "infected"), lcy_session_count (session, "wayfarers"), get_air (stage, "Truck"));
	g_assert_cmpuint (lcy_session_count (session, "infected"), ==, 0);
	g_assert_cmpuint (lcy_session_count (session, "wayfarers"), ==, 3);
	g_assert_null (lcy_actor_get_car (lcy_session_get_actor (session, "Survivor")));
	g_assert_cmpfloat (get_air (stage, "Truck"), <, 100.0);
}

/* What is in the trailer and the shop ends up with the survivor, and the air in the tires. */
static void
test_loot(
	void
){
	static const gchar *const found[] = { "compressor", "toolkit", "muffs", "note" };
	g_autoptr(LcyStage)       stage = NULL;
	LcyLoot                  *loot;
	guint                     i;

	stage = play ("loot", 64.0);
	loot = lcy_session_get_loot (lcy_stage_get_session (stage));
	for (i = 0; i < G_N_ELEMENTS (found); i++)
		g_assert_cmpuint (lcy_loot_count (loot, "Survivor", found[i]), ==, 1);
	g_assert_cmpuint (lcy_loot_count (loot, "Mara", "muffs"), ==, 0);
	g_assert_cmpfloat (get_air (stage, "Truck"), >, 235.0);
	g_assert_cmpfloat (get_air (stage, "Truck"), <, 245.0);
}

/* The wrong code does not stop the siren and the right one does; what it has called falls. */
static void
test_farm(
	void
){
	g_autoptr(LcyStage) stage = NULL;
	LcySession         *session;
	gfloat              at[3];

	stage = play ("farm", 136.0);
	session = lcy_stage_get_session (stage);
	g_assert_true (lcy_keypad_is_open (lcy_session_get_keypad (session, "AlarmPad")));
	g_test_message ("%u infected and %u wayfarers stand", lcy_session_count (session, "infected"), lcy_session_count (session, "wayfarers"));
	g_assert_cmpuint (lcy_session_count (session, "infected"), ==, 0);
	g_assert_cmpuint (lcy_session_count (session, "wayfarers"), ==, 3);
	g_assert_cmpuint (lcy_loot_count (lcy_session_get_loot (session), "Survivor", "keys"), ==, 1);
	/* upstairs */
	lcy_actor_get_position (lcy_session_get_actor (session, "Survivor"), at);
	g_assert_cmpfloat (at[1], >, 3.0f);
}

/* Out of the house and into the hut, and its door shuts behind all three. */
static void
test_raid(
	void
){
	static const gchar *const names[] = { "Survivor", "Mara", "Joss" };
	g_autoptr(LcyStage)       stage = NULL;
	LcySession               *session;
	LrgEntity3D              *door;
	guint                     i;

	stage = play ("raid", 64.0);
	session = lcy_stage_get_session (stage);
	g_assert_true (lcy_keypad_is_open (lcy_session_get_keypad (session, "BunkerPad")));
	for (i = 0; i < G_N_ELEMENTS (names); i++)
	{
		gfloat at[3];

		lcy_actor_get_position (lcy_session_get_actor (session, names[i]), at);
		g_assert_cmpfloat (at[0], >, 64.3f);
		g_assert_false (lcy_actor_is_down (lcy_session_get_actor (session, names[i])));
	}
	door = lrg_world3d_find_by_name (lcy_stage_get_world (stage), "HutDoor");
	g_assert_cmpfloat (lrg_door_component_get_openness (LRG_DOOR_COMPONENT (lrg_entity3d_get_component (door, LRG_TYPE_DOOR_COMPONENT))), <, 0.05);
}

/* Both cars get over the bridge, and nobody is left on the stairs of the bunker. */
static void
test_between(
	void
){
	static const gchar *const names[] = { "Survivor", "Mara", "Joss" };
	g_autoptr(LcyStage)       night = NULL;
	g_autoptr(LcyStage)       bunker = NULL;
	gfloat                    at[3];
	guint                     i;

	night = play ("night", 66.0);
	lrg_entity3d_get_world_position (lrg_world3d_find_by_name (lcy_stage_get_world (night), "Truck"), at);
	g_assert_cmpfloat (at[0], >, 30.0f);
	g_assert_cmpfloat (at[1], >, -0.5f);
	bunker = play ("bunker", 20.0);
	for (i = 0; i < G_N_ELEMENTS (names); i++)
	{
		lcy_actor_get_position (lcy_session_get_actor (lcy_stage_get_session (bunker), names[i]), at);
		g_assert_cmpfloat (at[0], >, 0.3f);
		g_assert_cmpfloat (at[1], <, 0.1f);
	}
}

/* Cars that were left behind stand in nothing: no pillar, no wall, no other car. */
static void
test_parked(
	void
){
	static const gchar *const levels[] = { "levels/station.rlevel", "levels/station-night.rlevel" };
	static const gchar *const cars[] = { "Patrol", "WreckBlue", "WreckSand" };
	guint                     l;
	guint                     c;
	guint                     i;
	guint                     k;

	for (l = 0; l < G_N_ELEMENTS (levels); l++)
	{
		g_autoptr(LcyStage) stage = NULL;
		g_autoptr(GError)   error = NULL;
		LrgWorld3D         *world;

		stage = lcy_stage_new (levels[l], FALSE, &error);
		g_assert_no_error (error);
		world = lcy_stage_get_world (stage);
		lrg_world3d_step (world, LCY_STEP);
		for (c = 0; c < G_N_ELEMENTS (cars); c++)
		{
			LrgEntity3D *car = lrg_world3d_find_by_name (world, cars[c]);
			gfloat       at[3];
			gfloat       q[4];

			g_assert_nonnull (car);
			lrg_entity3d_get_world_position (car, at);
			lrg_entity3d_get_world_rotation (car, q);
			/* lines from end to end of it, side by side and at two heights */
			for (i = 0; i < 10; i++)
			{
				const gfloat      from[3] = { -2.0f, i < 5 ? 0.55f : 1.1f, -0.84f + 0.42f * (gfloat)(i % 5u) };
				const gfloat      along[3] = { 4.0f, 0.0f, 0.0f };
				gfloat            start[3];
				gfloat            way[3];
				g_autoptr(GArray) hits = NULL;

				lrg_math3d_quat_rotate_vector (q, from, start);
				lrg_math3d_quat_rotate_vector (q, along, way);
				for (k = 0; k < 3; k++)
					start[k] += at[k];
				hits = lrg_dynamics_world_raycast_all (lrg_world3d_get_physics (world), start, way, 1.0f, LRG_PHYSICS_LAYERS_ALL, G_MAXUINT);
				/* the middle line meets the car itself; whatever else there is must not be there */
				for (k = 0; k < hits->len; k++)
				{
					const LrgRayHit *hit = &g_array_index (hits, LrgRayHit, k);
					LrgEntity3D     *whose = lrg_world3d_find_body_entity (world, hit->body);

					while (whose != NULL && whose != car)
						whose = lrg_entity3d_get_parent (whose);
					if (whose != car)
						g_error ("%s in %s stands in something at %.2f %.2f %.2f", cars[c], levels[l], (gdouble)hit->point[0], (gdouble)hit->point[1], (gdouble)hit->point[2]);
				}
			}
		}
	}
}

/* Four digits; the wrong ones are refused, and a star begins anew. */
static void
test_keypad(
	void
){
	g_autoptr(LcyKeypad) pad = NULL;
	g_autofree gchar    *one = NULL;
	g_autofree gchar    *same = NULL;
	g_autofree gchar    *other = NULL;
	const gchar         *key;
	gfloat               right;
	gfloat               up;

	g_assert_null (lcy_keypad_new ("12a4"));
	g_assert_null (lcy_keypad_new ("123"));
	pad = lcy_keypad_new ("4711");
	g_assert_cmpint (lcy_keypad_press (pad, '#'), ==, LCY_KEYPAD_NOTHING);
	for (key = "471"; *key != '\0'; key++)
		g_assert_cmpint (lcy_keypad_press (pad, *key), ==, LCY_KEYPAD_TAKEN);
	g_assert_cmpuint (lcy_keypad_get_n_typed (pad), ==, 3);
	g_assert_cmpint (lcy_keypad_press (pad, '2'), ==, LCY_KEYPAD_REFUSED);
	g_assert_cmpuint (lcy_keypad_get_n_typed (pad), ==, 0);
	(void)lcy_keypad_press (pad, '4');
	(void)lcy_keypad_press (pad, '*');
	for (key = "471"; *key != '\0'; key++)
		(void)lcy_keypad_press (pad, *key);
	g_assert_cmpint (lcy_keypad_press (pad, '1'), ==, LCY_KEYPAD_OPEN);
	g_assert_true (lcy_keypad_is_open (pad));
	/* of one game the same, of another another */
	one = lcy_keypad_draw_code (7, "AlarmPad");
	same = lcy_keypad_draw_code (7, "AlarmPad");
	other = lcy_keypad_draw_code (8, "AlarmPad");
	g_assert_cmpstr (one, ==, same);
	g_assert_cmpstr (one, !=, other);
	/* 5 is in the middle column */
	g_assert_true (lcy_keypad_find_key ('5', &right, &up));
	g_assert_cmpfloat_with_epsilon (right, 0.0f, 1e-5f);
	g_assert_false (lcy_keypad_find_key ('x', &right, &up));
}

/* Things change hands once, take their time, and only within reach. */
static void
test_containers(
	void
){
	g_autoptr(LcyLoot) loot = NULL;
	const gfloat       box[3] = { 2.0f, 0.0f, 0.0f };
	const gfloat       near_[3] = { 1.0f, 0.1f, 0.0f };
	const gfloat       far[3] = { -1.0f, 0.1f, 0.0f };
	gboolean           taken = FALSE;
	guint              i;
	guint              finds = 0;

	loot = lcy_loot_new ();
	lcy_loot_put (loot, lcy_loot_add_container (loot, "Box", box), "beans", 3);
	g_assert_cmpint (lcy_loot_find_near (loot, far), ==, -1);
	g_assert_cmpint (lcy_loot_find_near (loot, near_), ==, 0);
	g_assert_null (lcy_loot_search (loot, "A", 0, 0.5f * LCY_LOOT_TAKES));
	for (i = 0; i < 10; i++)
		finds += lcy_loot_search (loot, "A", 0, LCY_LOOT_TAKES) != NULL;
	g_assert_cmpuint (finds, ==, 1);
	g_assert_cmpuint (lcy_loot_count (loot, "A", "beans"), ==, 3);
	g_assert_nonnull (lcy_loot_get_item (loot, 0, 0, NULL, &taken));
	g_assert_true (taken);
	lcy_loot_give (loot, "A", "beans", -5);
	g_assert_cmpuint (lcy_loot_count (loot, "A", "beans"), ==, 0);
}

/* Each sound makes one, stays within a full sample, and ends when it should. */
static void
test_noises(
	void
){
	static const gdouble ends[] = { 0.0, 0.0, 0.0, 0.09, 0.75, 0.36, 0.0, 0.40, 0.75, 0.95 };
	g_autofree gfloat   *out = NULL;
	guint                kind;

	out = g_new (gfloat, 48000);
	for (kind = 0; kind < G_N_ELEMENTS (ends); kind++)
	{
		g_autoptr(LcyNoise) noise = lcy_noise_new ((LcyNoiseKind)kind, 3);
		gfloat              peak = 0.0f;
		gboolean            goes_on;
		guint               i;

		memset (out, 0, 48000 * sizeof *out);
		goes_on = lrg_audio_source_render (LRG_AUDIO_SOURCE (noise), out, 48000, 1, 48000);
		g_assert_cmpint (goes_on, ==, ends[kind] == 0.0);
		for (i = 0; i < 48000; i++)
		{
			peak = MAX (peak, ABS (out[i]));
			if (ends[kind] > 0.0 && i > (guint)(ends[kind] * 48000.0) + 2u)
				g_assert_cmpfloat (out[i], ==, 0.0f);
		}
		g_assert_cmpfloat (peak, >, 0.02f);
		g_assert_cmpfloat (peak, <=, 1.0f);
	}
}

/* The first step of a chapter shows no car that falls, and nobody beside one who drives it. */
static void
test_at_rest(
	void
){
	static const struct { const gchar *chapter; const gchar *who; const gchar *car; } begins[] = {
		{ "station", "Survivor", "Truck" }, { "night", "Mara", "Lead" }, { "raid", "Reaver2", "Raider1" }, { "lake", NULL, "Truck" }
	};
	guint i;

	for (i = 0; i < G_N_ELEMENTS (begins); i++)
	{
		g_autoptr(LcyStage) stage = play (begins[i].chapter, 0.1);
		LrgEntity3D        *car = lrg_world3d_find_by_name (lcy_stage_get_world (stage), begins[i].car);
		gfloat              before[3];
		gfloat              after[3];

		lrg_entity3d_get_world_position (car, before);
		lrg_world3d_step (lcy_stage_get_world (stage), LCY_STEP);
		lrg_entity3d_get_world_position (car, after);
		g_test_message ("%s: %s moves up and down with %.3f m/s", begins[i].chapter, begins[i].car, (gdouble)((after[1] - before[1]) / LCY_STEP));
		g_assert_cmpfloat (ABS (after[1] - before[1]) / LCY_STEP, <, 0.08f);
		if (begins[i].who != NULL)
			g_assert_true (lcy_actor_is_seated (lcy_session_get_actor (lcy_stage_get_session (stage), begins[i].who)));
	}
}

static gdouble
get_door(
	LcyStage    *stage,
	const gchar *car,
	const gchar *door
){
	LrgComponent *motor = lrg_entity3d_get_component (lrg_world3d_find_by_name (lcy_stage_get_world (stage), car), LRG_TYPE_MOTOR_VEHICLE_COMPONENT);

	return lrg_motor_vehicle_component_get_door (LRG_MOTOR_VEHICLE_COMPONENT (motor), door);
}

/* Somebody gets in by a door that opens before them and shuts behind them, and out again. */
static void
test_doors(
	void
){
	static const gdouble times[] = { 1.5, 5.0, 10.5, 13.5, 19.0 };
	static const gdouble doors[] = { 0.0, 1.0, 0.0, 1.0, 0.0 };
	guint                i;

	for (i = 0; i < G_N_ELEMENTS (times); i++)
	{
		g_autoptr(LcyStage) stage = play ("doors", times[i]);
		LcyActor           *actor = lcy_session_get_actor (lcy_stage_get_session (stage), "Survivor");

		g_test_message ("after %.1f s the door is open by %.2f", times[i], get_door (stage, "Truck", "door-left"));
		g_assert_cmpfloat_with_epsilon (get_door (stage, "Truck", "door-left"), doors[i], 0.05);
		g_assert_cmpint (lcy_actor_is_seated (actor), ==, i == 2);
		g_assert_cmpint (lcy_actor_get_car (actor) != NULL, ==, i < 4);
	}
}

/* All that is said can be heard, one after the other. */
static void
test_voices(
	void
){
	static const gchar *const names[] = { "lake", "station", "loot", "night", "farm", "raid", "bunker" };
	g_autofree gchar         *data = lcy_data_folder ();
	guint                     i;

	for (i = 0; i < G_N_ELEMENTS (names); i++)
	{
		g_autoptr(LcyChapter) chapter = NULL;
		g_autoptr(GError)     error = NULL;
		g_autofree gchar     *file = g_strconcat (names[i], ".chapter.yaml", NULL);
		g_autofree gchar     *path = g_build_filename (data, "chapters", file, NULL);

		chapter = lcy_chapter_new_from_file (path, &error);
		g_assert_no_error (error);
		lcy_chapter_load_voices (chapter);
		if (!lcy_chapter_check_voices (chapter, &error))
			g_error ("%s: %s", names[i], error->message);
	}
}

int
main(
	int    argc,
	char **argv
){
	g_test_init (&argc, &argv, NULL);
	g_test_add_func ("/story/station", test_station);
	g_test_add_func ("/story/loot", test_loot);
	g_test_add_func ("/story/farm", test_farm);
	g_test_add_func ("/story/raid", test_raid);
	g_test_add_func ("/story/night-and-bunker", test_between);
	g_test_add_func ("/places/parked", test_parked);
	g_test_add_func ("/places/at-rest", test_at_rest);
	g_test_add_func ("/people/doors", test_doors);
	g_test_add_func ("/people/voices", test_voices);
	g_test_add_func ("/keypad/codes", test_keypad);
	g_test_add_func ("/loot/containers", test_containers);
	g_test_add_func ("/noise/kinds", test_noises);
	return g_test_run ();
}
