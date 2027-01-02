/* test-chapter.c - chapters, their cues and cameras, and driving by intents
 *
 * Copyright 2027 Zach Podbielniak
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "lcy-chapter.h"
#include "lcy-config.h"
#include "lcy-intent.h"

#include <math.h>
#include <string.h>

static void
test_wrong(
	void
){
	static const struct
	{
		const gchar *text;
		const gchar *says;
	} cases[] = {
		{ "[]", "a chapter is a mapping" },
		{ "length: 3", "level" },
		{ "{level: x, lenght: 3}", "lenght" },
		{ "{level: x, length: 0}", "length" },
		{ "{level: x}", "no camera" },
		{ "{level: x, cameras: [{from: 0, kind: crane}]}", "cameras[0]: kind" },
		{ "{level: x, cameras: [{from: 0, kind: chase}]}", "cameras[0]: of" },
		{ "{level: x, cameras: [{from: 0, kind: fixed, eye: [1, 2]}]}", "three numbers" },
		{ "{level: x, cameras: [{from: 3, kind: fixed}, {from: 1, kind: fixed}]}", "cameras[1]" },
		{ "{level: x, cameras: [{from: 0, kind: fixed}], cues: [{at: 1}]}", "cues[0]" },
		{ "{level: x, cameras: [{from: 0, kind: fixed}], cues: [{at: 1, set: A.b, to: 3}]}", "cues[0]" },
		{ "{level: x, cameras: [{from: 0, kind: fixed}], cues: [{at: 1, tires: A, kpa: 2}]}", "kpa" },
		{ "{level: x, cameras: [{from: 0, kind: fixed}], cues: 3}", "lists" },
		{ "{level: x, cameras: [{from: 0, kind: fixed}], lines: [{from: 3, until: 2, says: a}]}", "lines[0]" },
	};
	guint i;

	for (i = 0; i < G_N_ELEMENTS (cases); i++)
	{
		g_autoptr(LcyChapter) chapter = NULL;
		g_autoptr(GError)     error = NULL;

		chapter = lcy_chapter_new_from_data (cases[i].text, "bad", &error);
		g_assert_null (chapter);
		g_assert_nonnull (error);
		if (strstr (error->message, cases[i].says) == NULL)
			g_error ("'%s' says '%s' and not '%s'", cases[i].text, error->message, cases[i].says);
	}
}

static void
test_subtitles(
	void
){
	g_autoptr(LcyChapter) chapter = NULL;
	g_autoptr(GError)     error = NULL;
	const gchar          *who;

	chapter = lcy_chapter_new_from_data ("{level: x, length: 9, cameras: [{from: 0, kind: fixed}], lines: [{from: 1, until: 2, who: Ada, says: Run}, {from: 3, until: 4, says: Quiet}]}", "some", &error);
	g_assert_no_error (error);
	g_assert_null (lcy_chapter_get_subtitle (chapter, 0.5, &who));
	g_assert_cmpstr (lcy_chapter_get_subtitle (chapter, 1.0, &who), ==, "Run");
	g_assert_cmpstr (who, ==, "Ada");
	g_assert_null (lcy_chapter_get_subtitle (chapter, 2.0, &who));
	g_assert_null (who);
	g_assert_cmpstr (lcy_chapter_get_subtitle (chapter, 3.5, NULL), ==, "Quiet");
}

/* All chapters that come with the game can be read. */
static void
test_shipped(
	void
){
	g_autofree gchar *data = NULL;
	g_autofree gchar *folder = NULL;
	g_autoptr(GDir)   dir = NULL;
	const gchar      *name;
	guint             n = 0;

	data = lcy_data_folder ();
	g_assert_nonnull (data);
	folder = g_build_filename (data, "chapters", NULL);
	dir = g_dir_open (folder, 0, NULL);
	g_assert_nonnull (dir);
	while ((name = g_dir_read_name (dir)) != NULL)
	{
		g_autoptr(LcyChapter) chapter = NULL;
		g_autoptr(GError)     error = NULL;
		g_autofree gchar     *path = NULL;
		g_autofree gchar     *level = NULL;

		if (!g_str_has_suffix (name, ".chapter.yaml"))
			continue;
		path = g_build_filename (folder, name, NULL);
		chapter = lcy_chapter_new_from_file (path, &error);
		g_assert_no_error (error);
		level = g_build_filename (data, lcy_chapter_get_level (chapter), NULL);
		g_assert_true (g_file_test (level, G_FILE_TEST_IS_REGULAR));
		n++;
	}
	g_assert_cmpuint (n, >, 0);
}

/* Goes on for some seconds with one intent, and says where the truck is then. */
static void
go_on(
	LcyStage       *stage,
	LrgEntity3D    *truck,
	LcyDriveIntent  intent,
	gdouble         seconds,
	gfloat         *at
){
	guint i;

	for (i = 0; i < (guint)(seconds * 60.0); i++)
	{
		g_assert_true (lcy_drive (truck, &intent, LCY_STEP));
		lrg_world3d_step (lcy_stage_get_world (stage), LCY_STEP);
	}
	lrg_entity3d_get_world_position (truck, at);
}

/* The truck does what somebody at its wheel wants, twice the same. */
static void
test_drive(
	void
){
	gfloat ends[2][3];
	guint  run;

	for (run = 0; run < 2; run++)
	{
		g_autoptr(LcyStage)  stage = NULL;
		g_autoptr(GError)    error = NULL;
		LrgEntity3D         *truck;
		gfloat               a[3], b[3], c[3], d[3];
		const LcyDriveIntent rest = { 0.0f, 0.0f, FALSE, FALSE };
		const LcyDriveIntent ahead = { 0.6f, 0.0f, FALSE, FALSE };
		const LcyDriveIntent right = { 0.4f, 1.0f, FALSE, FALSE };
		const LcyDriveIntent back = { -1.0f, 0.0f, FALSE, FALSE };

		stage = lcy_stage_new ("levels/truck.rlevel", FALSE, &error);
		g_assert_no_error (error);
		truck = lrg_world3d_find_by_name (lcy_stage_get_world (stage), "Truck");
		g_assert_nonnull (truck);
		go_on (stage, truck, rest, 1.0, a);
		go_on (stage, truck, ahead, 4.0, b);
		g_assert_cmpfloat (b[0] - a[0], >, 5.0f);
		g_assert_cmpfloat (fabsf (b[2] - a[2]), <, 0.5f);
		/* +Z is on the right of somebody who looks along +X */
		go_on (stage, truck, right, 2.5, c);
		g_assert_cmpfloat (c[2] - b[2], >, 0.5f);
		/* it brakes until it stands, and only then goes back */
		go_on (stage, truck, back, 1.0, d);
		g_assert_cmpfloat (d[0], >, c[0]);
		go_on (stage, truck, back, 7.0, ends[run]);
		g_assert_cmpfloat (hypotf (ends[run][0] - d[0], ends[run][2] - d[2]), >, 2.0f);
		/* something without wheels cannot be driven */
		g_assert_false (lcy_drive (lrg_world3d_find_by_name (lcy_stage_get_world (stage), "Ground"), &ahead, LCY_STEP));
	}
	g_assert_cmpmem (ends[0], sizeof ends[0], ends[1], sizeof ends[1]);
}

/* Cues reach what they name, and say so when it is not there. */
static void
test_cues(
	void
){
	static const gchar    text[] =
		"level: levels/truck.rlevel\nlength: 5\n"
		"cameras: [{from: 0, kind: chase, of: Truck}, {from: 2, kind: fixed, eye: [0, 9, 0], to: [1, 0, 0]}]\n"
		"cues:\n"
		"  - {at: 1, tires: Truck, kpa: 95}\n"
		"  - {at: 1, set: Truck.motor-vehicle3d.lights, to: low}\n"
		"  - {at: 1, lamps: Truck.light-bar, to: true}\n"
		"  - {at: 3, set: Nobody.motor-vehicle3d.lights, to: low}\n"
		"  - {at: 4, set: Truck.motor-vehicle3d.lights, to: purple}\n";
	g_autoptr(LcyChapter) chapter = NULL;
	g_autoptr(LcyStage)   stage = NULL;
	g_autoptr(GError)     error = NULL;
	LrgComponent         *motor;
	LrgComponent         *lamp;
	LcyView               view;
	gint                  lights;
	gboolean              on;

	chapter = lcy_chapter_new_from_data (text, "cues", &error);
	g_assert_no_error (error);
	stage = lcy_stage_new (lcy_chapter_get_level (chapter), FALSE, &error);
	g_assert_no_error (error);
	lrg_world3d_step (lcy_stage_get_world (stage), LCY_STEP);
	motor = lrg_entity3d_get_component (lrg_world3d_find_by_name (lcy_stage_get_world (stage), "Truck"), LRG_TYPE_MOTOR_VEHICLE_COMPONENT);
	lamp = lrg_entity3d_get_component (lrg_world3d_find_by_name (lcy_stage_get_world (stage), "light-bar"), LRG_TYPE_LAMP_COMPONENT);

	g_assert_true (lcy_chapter_play (chapter, stage, 0.0, 1.0, &error));
	g_object_get (motor, "lights", &lights, NULL);
	g_assert_cmpint (lights, ==, LRG_CAR_LIGHTS_OFF);
	g_assert_true (lcy_chapter_play (chapter, stage, 1.0, 2.0, &error));
	g_object_get (motor, "lights", &lights, NULL);
	g_object_get (lamp, "on", &on, NULL);
	g_assert_cmpint (lights, ==, LRG_CAR_LIGHTS_LOW);
	g_assert_true (on);
	g_assert_cmpfloat (lrg_tire_get_pressure (lrg_motor_vehicle_get_tire (lrg_motor_vehicle_component_get_vehicle (LRG_MOTOR_VEHICLE_COMPONENT (motor)), 1, 1)), ==, 95.0);

	g_assert_false (lcy_chapter_play (chapter, stage, 3.0, 3.5, &error));
	g_assert_nonnull (strstr (error->message, "Nobody"));
	g_clear_error (&error);
	g_assert_false (lcy_chapter_play (chapter, stage, 4.0, 4.5, &error));
	g_assert_nonnull (strstr (error->message, "purple"));
	g_clear_error (&error);

	/* behind the truck, which looks along +X, and then somewhere else */
	lcy_chapter_look (chapter, stage, 0.0, 1.0 / 60.0, &view);
	g_assert_true (view.cut);
	g_assert_cmpfloat (view.eye[0], <, -5.0f);
	g_assert_cmpfloat (view.target[0], >, view.eye[0]);
	lcy_chapter_look (chapter, stage, 0.1, 1.0 / 60.0, &view);
	g_assert_false (view.cut);
	lcy_chapter_look (chapter, stage, 2.0, 1.0 / 60.0, &view);
	g_assert_true (view.cut);
	/* a hand holds it */
	g_assert_cmpfloat_with_epsilon (view.eye[1], 9.0f, 0.02f);
}

/* The truck gets along the lake, through both muds and the shallows, behind the lead car. */
static void
test_lake(
	void
){
	g_autoptr(LcyChapter) chapter = NULL;
	g_autoptr(LcyStage)   stage = NULL;
	g_autoptr(GError)     error = NULL;
	g_autofree gchar     *data = NULL;
	g_autofree gchar     *path = NULL;
	LrgWorld3D           *world;
	gfloat                truck[3], lead[3];
	guint                 i;

	data = lcy_data_folder ();
	path = g_build_filename (data, "chapters", "lake.chapter.yaml", NULL);
	chapter = lcy_chapter_new_from_file (path, &error);
	g_assert_no_error (error);
	stage = lcy_stage_new (lcy_chapter_get_level (chapter), FALSE, &error);
	g_assert_no_error (error);
	world = lcy_stage_get_world (stage);
	lrg_world3d_remove_entity (world, lrg_world3d_find_by_name (world, "Air"));
	for (i = 0; i < 40 * 60; i++)
	{
		if (i > 0 && !lcy_chapter_play (chapter, stage, i == 1 ? 0.0 : i / 60.0, (i + 1) / 60.0, &error))
			g_error ("%s", error->message);
		lrg_world3d_step (world, LCY_STEP);
	}
	lrg_entity3d_get_world_position (lrg_world3d_find_by_name (world, "Truck"), truck);
	lrg_entity3d_get_world_position (lrg_world3d_find_by_name (world, "Lead"), lead);
	g_test_message ("after 40 s: truck at %.1f, lead at %.1f", (gdouble)truck[0], (gdouble)lead[0]);
	g_assert_cmpfloat (truck[0], >, 70.0f);
	g_assert_cmpfloat (lead[0], >, truck[0] + 10.0f);
}

int
main(
	int    argc,
	char **argv
){
	g_test_init (&argc, &argv, NULL);
	g_test_add_func ("/chapter/wrong", test_wrong);
	g_test_add_func ("/chapter/subtitles", test_subtitles);
	g_test_add_func ("/chapter/shipped", test_shipped);
	g_test_add_func ("/chapter/cues", test_cues);
	g_test_add_func ("/intent/drive", test_drive);
	g_test_add_func ("/lake/gets-through", test_lake);
	return g_test_run ();
}
