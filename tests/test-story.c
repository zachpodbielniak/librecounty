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
	g_assert_true (lcy_chapter_populate (chapter, stage, lcy_config_get_rules (config), &error));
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
	static const gdouble ends[] = { 0.0, 0.0, 0.0, 0.09, 0.75, 0.36, 0.0 };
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

int
main(
	int    argc,
	char **argv
){
	g_test_init (&argc, &argv, NULL);
	g_test_add_func ("/story/station", test_station);
	g_test_add_func ("/story/loot", test_loot);
	g_test_add_func ("/loot/containers", test_containers);
	g_test_add_func ("/noise/kinds", test_noises);
	return g_test_run ();
}
