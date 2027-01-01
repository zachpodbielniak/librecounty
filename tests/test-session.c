/* test-session.c - who sees, chases, shoots and falls
 *
 * Copyright 2027 Zach Podbielniak
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include <math.h>

#include "../src/lcy-chapter.h"
#include "../src/lcy-config.h"

/* Everybody of the yard, without pictures and sound; orders only when @cues. */
static LcyStage *
open_yard(
	LcyChapter **chapter
){
	g_autoptr(LcyConfig)  config = NULL;
	g_autoptr(LcyStage)   stage = NULL;
	g_autoptr(GError)     error = NULL;
	g_autofree gchar     *data = NULL;
	g_autofree gchar     *path = NULL;
	g_autofree gchar     *shipped = NULL;
	g_autofree gchar     *text = NULL;

	data = lcy_data_folder ();
	path = g_build_filename (data, "chapters", "yard.chapter.yaml", NULL);
	shipped = g_build_filename (data, "librecounty.yaml", NULL);
	g_assert_true (g_file_get_contents (shipped, &text, NULL, &error));
	config = lcy_config_new_from_data (text, "librecounty.yaml", &error);
	g_assert_no_error (error);
	*chapter = lcy_chapter_new_from_file (path, &error);
	g_assert_no_error (error);
	stage = lcy_stage_new (lcy_chapter_get_level (*chapter), FALSE, &error);
	g_assert_no_error (error);
	g_assert_true (lcy_chapter_populate (*chapter, stage, lcy_config_get_rules (config), 7, &error));
	return (LcyStage *)g_steal_pointer (&stage);
}

static void
play(
	LcyStage   *stage,
	LcyChapter *chapter,
	guint       from,
	guint       to
){
	g_autoptr(GError) error = NULL;
	guint             i;

	for (i = from; i < to; i++)
	{
		if (chapter != NULL && i > 0 && !lcy_chapter_play (chapter, stage, i == 1 ? 0.0 : i / 60.0, (i + 1) / 60.0, &error))
			g_error ("%s", error->message);
		lcy_stage_step (stage);
	}
}

/* Two with carbines stop five; and the same things happen each time. */
static void
test_fight(
	void
){
	gfloat ends[2][7][3];
	guint  run;
	guint  i;

	for (run = 0; run < 2; run++)
	{
		g_autoptr(LcyChapter) chapter = NULL;
		g_autoptr(LcyStage)   stage = NULL;
		LcySession           *session;

		stage = open_yard (&chapter);
		session = lcy_stage_get_session (stage);
		g_assert_cmpuint (lcy_session_get_n_actors (session), ==, 7);
		play (stage, chapter, 0, 18 * 60);
		for (i = 0; i < 7; i++)
			lcy_actor_get_position (lcy_session_get_nth (session, i), ends[run][i]);
		g_test_message ("%u of 5 infected and %u of 2 wayfarers stand", lcy_session_count (session, "infected"), lcy_session_count (session, "wayfarers"));
		g_assert_cmpuint (lcy_session_count (session, "infected"), ==, 0);
		g_assert_cmpuint (lcy_session_count (session, "wayfarers"), ==, 2);
	}
	for (i = 0; i < 7; i++)
		g_assert_cmpfloat_with_epsilon (hypotf (ends[0][i][0] - ends[1][i][0], ends[0][i][2] - ends[1][i][2]), 0.0f, 1e-4f);
}

/* Without a shot nobody wakes up; a noise wakes those who are near, and they bite. */
static void
test_noise(
	void
){
	const gfloat          there[3] = { 13.0f, 0.0f, 2.0f };
	g_autoptr(LcyChapter) chapter = NULL;
	g_autoptr(LcyStage)   stage = NULL;
	LcySession           *session;
	LcyOrder              order;
	gfloat                at[3];

	stage = open_yard (&chapter);
	session = lcy_stage_get_session (stage);
	play (stage, NULL, 0, 120);
	lcy_actor_get_position (lcy_session_get_actor (session, "Inf1"), at);
	g_assert_cmpfloat_with_epsilon (at[0], 17.0f, 0.02f);
	/* the first stands 4 m from there, the fourth 14 */
	lcy_session_make_noise (session, there, 5.0f);
	play (stage, NULL, 120, 300);
	lcy_actor_get_position (lcy_session_get_actor (session, "Inf1"), at);
	g_assert_cmpfloat (at[0], <, 15.5f);
	lcy_actor_get_position (lcy_session_get_actor (session, "Inf4"), at);
	g_assert_cmpfloat_with_epsilon (at[0], 24.0f, 0.02f);
	/* somebody without orders to fight loses health to one that reaches them */
	memset (&order, 0, sizeof order);
	order.n_places = 1;
	order.places[0][0] = 12.5f;
	order.places[0][1] = -3.0f;
	order.pace = 3.0f;
	g_assert_true (lcy_session_order (session, "Mara", &order));
	g_assert_false (lcy_session_order (session, "Nobody", &order));
	g_assert_false (lcy_session_has_arrived (session, "Mara"));
	play (stage, NULL, 300, 900);
	g_assert_true (lcy_session_has_arrived (session, "Mara"));
	g_test_message ("Mara has %.0f left", (gdouble)lcy_actor_get_health (lcy_session_get_actor (session, "Mara")));
	g_assert_cmpfloat (lcy_actor_get_health (lcy_session_get_actor (session, "Mara")), <, 100.0f);
}

/* Somebody who is played goes where their intent says, and not through walls. */
static void
test_intent(
	void
){
	g_autoptr(LcyChapter) chapter = NULL;
	g_autoptr(LcyStage)   stage = NULL;
	LcySession           *session;
	LcyWalkIntent         intent;
	const gfloat          before[3] = { 7.0f, 0.0f, 3.0f };
	gfloat                at[3];

	stage = open_yard (&chapter);
	session = lcy_stage_get_session (stage);
	play (stage, NULL, 0, 2);
	lcy_actor_place (lcy_session_get_actor (session, "Survivor"), before, 0.0f);
	lcy_session_set_mind (session, "Survivor", LCY_MIND_NONE);
	memset (&intent, 0, sizeof intent);
	intent.move[0] = 3.0f;
	lcy_session_set_intent (session, "Survivor", &intent);
	play (stage, NULL, 2, 122);
	lcy_actor_get_position (lcy_session_get_actor (session, "Survivor"), at);
	/* the wall begins at 8.85 m */
	g_assert_cmpfloat (at[0], >, 8.3f);
	g_assert_cmpfloat (at[0], <, 8.85f);
}

int
main(
	int    argc,
	char **argv
){
	g_test_init (&argc, &argv, NULL);
	g_test_add_func ("/session/fight", test_fight);
	g_test_add_func ("/session/noise", test_noise);
	g_test_add_func ("/session/intent", test_intent);
	return g_test_run ();
}
