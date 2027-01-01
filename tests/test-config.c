/* test-config.c - librecounty.yaml, factions and who may hurt whom
 *
 * Copyright 2027 Zach Podbielniak
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "lcy-config.h"

#include <glib/gstdio.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

static void
test_defaults(
	void
){
	g_autoptr(LcyConfig) config = NULL;
	g_autoptr(GError)    error = NULL;

	config = lcy_config_new_from_data ("", "empty", &error);
	g_assert_no_error (error);
	g_assert_cmpint (lcy_config_get_video (config)->width, ==, 1280);
	g_assert_cmpstr (lcy_config_get_video (config)->quality, ==, "medium");
	g_assert_cmpfloat (lcy_config_get_audio (config)->hearing, ==, 1.0);
}

static void
test_values(
	void
){
	g_autoptr(LcyConfig) config = NULL;
	g_autoptr(GError)    error = NULL;

	config = lcy_config_new_from_data ("video: {width: 1920, fullscreen: true, quality: high, fov: 60.5}\naudio: {ringing: 0}\ncontrols:\n", "some", &error);
	g_assert_no_error (error);
	g_assert_cmpint (lcy_config_get_video (config)->width, ==, 1920);
	g_assert_cmpint (lcy_config_get_video (config)->height, ==, 720);
	g_assert_true (lcy_config_get_video (config)->fullscreen);
	g_assert_cmpstr (lcy_config_get_video (config)->quality, ==, "high");
	g_assert_cmpfloat (lcy_config_get_video (config)->fov, ==, 60.5);
	g_assert_cmpfloat (lcy_config_get_audio (config)->ringing, ==, 0.0);
}

static void
test_wrong(
	void
){
	static const struct
	{
		const gchar *text;
		gint         code;
		const gchar *says;
	} cases[] = {
		{ "video: {widht: 3}", LCY_CONFIG_ERROR_KEY, "video.widht" },
		{ "vidoe: {width: 3}", LCY_CONFIG_ERROR_KEY, "vidoe" },
		{ "video: {width: 3}", LCY_CONFIG_ERROR_VALUE, "320" },
		{ "video: {width: 1280.5}", LCY_CONFIG_ERROR_VALUE, "video.width" },
		{ "video: {fov: nan}", LCY_CONFIG_ERROR_VALUE, "video.fov" },
		{ "video: {fov: 50 degrees}", LCY_CONFIG_ERROR_VALUE, "video.fov" },
		{ "video: {fov: [50]}", LCY_CONFIG_ERROR_VALUE, "video.fov" },
		{ "video: {quality: best}", LCY_CONFIG_ERROR_VALUE, "photoreal" },
		{ "video: {fullscreen: maybe}", LCY_CONFIG_ERROR_VALUE, "true or false" },
		{ "video: 3", LCY_CONFIG_ERROR_VALUE, "video" },
		{ "[1, 2]", LCY_CONFIG_ERROR_VALUE, "mapping" },
		{ "video: {width: [", LCY_CONFIG_ERROR_PARSE, "bad" },
		{ "factions: {a: {b: hostile}}", LCY_CONFIG_ERROR_KEY, "no other faction b" },
		{ "factions: {a: {a: hostile}}", LCY_CONFIG_ERROR_KEY, "no other faction a" },
		{ "factions: {a: {b: angry}, b: }", LCY_CONFIG_ERROR_VALUE, "factions.a.b" },
		{ "factions: {a: hostile}", LCY_CONFIG_ERROR_VALUE, "factions.a" },
	};
	guint i;

	for (i = 0; i < G_N_ELEMENTS (cases); i++)
	{
		g_autoptr(LcyConfig) config = NULL;
		g_autoptr(GError)    error = NULL;

		config = lcy_config_new_from_data (cases[i].text, "bad", &error);
		g_assert_null (config);
		g_assert_error (error, LCY_CONFIG_ERROR, cases[i].code);
		if (strstr (error->message, cases[i].says) == NULL)
			g_error ("'%s' says '%s' and not '%s'", cases[i].text, error->message, cases[i].says);
	}
}

/* The file that comes with the game. */
static void
test_shipped(
	void
){
	g_autoptr(LcyConfig) config = NULL;
	g_autoptr(GError)    error = NULL;
	g_autofree gchar    *text = NULL;
	g_autofree gchar    *foes = NULL;

	g_assert_true (g_file_get_contents ("data/librecounty.yaml", &text, NULL, &error));
	config = lcy_config_new_from_data (text, "librecounty.yaml", &error);
	g_assert_no_error (error);
	foes = lcy_rules_dup_foes (lcy_config_get_rules (config), "wayfarers");
	g_assert_cmpstr (foes, ==, "infected, reavers");
	/* hostility goes both ways, said once */
	g_assert_cmpint (lcy_rules_get_relation (lcy_config_get_rules (config), "infected", "reavers"), ==, LCY_RELATION_HOSTILE);
}

static void
test_who_may_hurt_whom(
	void
){
	g_autoptr(LcyRules) rules = NULL;
	const LcySide       one = { "wayfarers", 1, TRUE };
	const LcySide       mate = { "wayfarers", 1, TRUE };
	const LcySide       ally = { "reavers", 1, TRUE };
	const LcySide       stranger = { "wayfarers", 2, TRUE };
	const LcySide       loner = { NULL, 0, TRUE };
	const LcySide       guide = { "wayfarers", 0, FALSE };
	const LcySide       infected = { "infected", 0, FALSE };

	rules = lcy_rules_new ();
	lcy_rules_add_faction (rules, "wayfarers");
	lcy_rules_add_faction (rules, "reavers");
	lcy_rules_add_faction (rules, "infected");
	g_assert_true (lcy_rules_set_relation (rules, "wayfarers", "infected", LCY_RELATION_HOSTILE));

	/* with PvP off no player hurts another, and the infected hurt everybody */
	g_assert_false (lcy_rules_may_hurt (rules, &one, &stranger));
	g_assert_false (lcy_rules_may_hurt (rules, &loner, &one));
	g_assert_true (lcy_rules_may_hurt (rules, &one, &infected));
	g_assert_true (lcy_rules_may_hurt (rules, &infected, &one));
	g_assert_false (lcy_rules_may_hurt (rules, &one, &guide));

	/* with PvP on everybody does, but not within a group, whatever their factions are */
	lcy_rules_set_pvp (rules, TRUE);
	g_assert_true (lcy_rules_may_hurt (rules, &one, &stranger));
	g_assert_true (lcy_rules_may_hurt (rules, &loner, &loner));
	g_assert_false (lcy_rules_may_hurt (rules, &one, &mate));
	g_assert_false (lcy_rules_may_hurt (rules, &one, &ally));
	g_assert_false (lcy_rules_may_hurt (rules, &one, &guide));

	lcy_rules_set_friendly_fire (rules, TRUE);
	g_assert_true (lcy_rules_may_hurt (rules, &one, &mate));
	g_assert_true (lcy_rules_may_hurt (rules, &one, &guide));
}

typedef struct
{
	GMainLoop *loop;
	LcyConfig *config;
	GError    *error;
	guint      beats;
	gint       pipe;
} Wait;

static void
on_loaded(
	GObject      *source,
	GAsyncResult *result,
	gpointer      data
){
	Wait *wait;

	(void)source;
	wait = (Wait *)data;
	wait->config = lcy_config_load_finish (result, &wait->error);
	g_main_loop_quit (wait->loop);
}

/* After ten beats somebody writes into the pipe that the file is. */
static gboolean
on_beat(
	gpointer data
){
	static const gchar text[] = "video: {width: 999}\n";
	Wait              *wait;

	wait = (Wait *)data;
	if (++wait->beats != 10)
		return G_SOURCE_CONTINUE;
	g_assert_cmpint (write (wait->pipe, text, sizeof text - 1), ==, (gssize)(sizeof text - 1));
	g_assert_true (g_close (wait->pipe, NULL));
	return G_SOURCE_REMOVE;
}

/* A file that does not come must not stop the loop that asked for it. */
static void
test_stalled_file(
	void
){
	g_autofree gchar *folder = NULL;
	g_autofree gchar *path = NULL;
	Wait              wait = { NULL, NULL, NULL, 0, -1 };

	folder = g_dir_make_tmp ("lcy-config-XXXXXX", NULL);
	path = g_build_filename (folder, "slow.yaml", NULL);
	g_assert_cmpint (mkfifo (path, 0600), ==, 0);
	wait.pipe = g_open (path, O_RDWR | O_CLOEXEC, 0);
	g_assert_cmpint (wait.pipe, >=, 0);
	wait.loop = g_main_loop_new (NULL, FALSE);
	lcy_config_load_async (path, NULL, on_loaded, &wait);
	(void)g_timeout_add (10, on_beat, &wait);
	g_main_loop_run (wait.loop);
	g_assert_no_error (wait.error);
	g_assert_cmpuint (wait.beats, >=, 10);
	g_assert_cmpint (lcy_config_get_video (wait.config)->width, ==, 999);
	g_object_unref (wait.config);
	g_main_loop_unref (wait.loop);
	(void)g_unlink (path);
	(void)g_rmdir (folder);
}

int
main(
	int    argc,
	char **argv
){
	g_test_init (&argc, &argv, NULL);
	g_test_add_func ("/config/defaults", test_defaults);
	g_test_add_func ("/config/values", test_values);
	g_test_add_func ("/config/wrong", test_wrong);
	g_test_add_func ("/config/shipped", test_shipped);
	g_test_add_func ("/config/stalled-file", test_stalled_file);
	g_test_add_func ("/rules/who-may-hurt-whom", test_who_may_hurt_whom);
	return g_test_run ();
}
