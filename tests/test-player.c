/* test-player.c - the demo, played by keys alone
 *
 * Copyright 2027 Zach Podbielniak
 * SPDX-License-Identifier: AGPL-3.0-or-later
 *
 * A hand that holds keys down as a person would: it looks somewhere, walks there and
 * presses E.  What it does not do is reach into the game.
 */

#include <math.h>
#include <string.h>

#include "../src/lcy-play.h"

typedef struct
{
	LcyConfig  *config;
	LcyChapter *chapter;
	LcyStage   *stage;
	LcyPlayer  *player;
	LcyActor   *self;
	gdouble     clock;
	LcyKeys     keys;
} Hand;

static void
open_chapter(
	Hand        *hand,
	const gchar *name
){
	g_autoptr(GError) error = NULL;
	g_autofree gchar *data = NULL;
	g_autofree gchar *file = NULL;
	g_autofree gchar *path = NULL;
	g_autofree gchar *shipped = NULL;
	g_autofree gchar *text = NULL;
	LrgEntity3D      *air;

	memset (hand, 0, sizeof *hand);
	data = lcy_data_folder ();
	file = g_strconcat (name, ".chapter.yaml", NULL);
	path = g_build_filename (data, "chapters", file, NULL);
	shipped = g_build_filename (data, "librecounty.yaml", NULL);
	g_assert_true (g_file_get_contents (shipped, &text, NULL, &error));
	hand->config = lcy_config_new_from_data (text, "librecounty.yaml", &error);
	g_assert_no_error (error);
	hand->chapter = lcy_chapter_new_from_file (path, &error);
	g_assert_no_error (error);
	hand->stage = lcy_stage_new (lcy_chapter_get_level (hand->chapter), FALSE, &error);
	g_assert_no_error (error);
	g_assert_true (lcy_chapter_populate (hand->chapter, hand->stage, lcy_config_get_rules (hand->config), 31, &error));
	air = lrg_world3d_find_by_name (lcy_stage_get_world (hand->stage), "Air");
	if (air != NULL)
		lrg_world3d_remove_entity (lcy_stage_get_world (hand->stage), air);
	hand->player = lcy_player_new (hand->stage, hand->chapter, "Survivor", "Truck");
	/* a chapter that is only a drive has no people */
	if (lcy_stage_get_session (hand->stage) != NULL)
		hand->self = lcy_session_get_actor (lcy_stage_get_session (hand->stage), "Survivor");
}

static void
close_chapter(
	Hand *hand
){
	g_clear_object (&hand->player);
	g_clear_object (&hand->stage);
	g_clear_object (&hand->chapter);
	g_clear_object (&hand->config);
}

static void
hold(
	Hand    *hand,
	gdouble  seconds
){
	g_autoptr(GError) error = NULL;
	guint             i;

	for (i = 0; i < (guint)(seconds * 60.0 + 0.5); i++)
	{
		if (!lcy_play_step (hand->chapter, hand->stage, hand->player, &hand->keys, &hand->clock, &error))
			g_error ("%s", error->message);
		/* pressed once, not held */
		hand->keys.use = FALSE;
		hand->keys.winch = FALSE;
		hand->keys.digit = '\0';
	}
}

/* Looks at a place, and goes there when it is further away than @near_. */
static void
walk(
	Hand   *hand,
	gfloat  x,
	gfloat  z,
	gfloat  near_
){
	guint i;

	for (i = 0; i < 40 * 60; i++)
	{
		LcyView view;
		gfloat  at[3];
		gfloat  turn;

		lcy_actor_get_position (hand->self, at);
		if (hypotf (x - at[0], z - at[2]) < near_)
			break;
		lcy_player_look (hand->player, &view);
		turn = remainderf (atan2f (-(z - at[2]), x - at[0]) - atan2f (-(view.target[2] - view.eye[2]), view.target[0] - view.eye[0]), 2.0f * (gfloat)G_PI);
		hand->keys.turn = CLAMP (-turn * 180.0f / (gfloat)G_PI, -12.0f, 12.0f);
		hand->keys.ahead = fabsf (turn) < 0.5f ? 1.0f : 0.0f;
		hold (hand, 1.0 / 60.0);
	}
	hand->keys.turn = hand->keys.ahead = 0.0f;
	g_assert_cmpint (i, <, 40 * 60);
}

static void
press_use(
	Hand        *hand,
	const gchar *expects
){
	hold (hand, 0.1);
	if (lcy_player_get_hint (hand->player) == NULL || strstr (lcy_player_get_hint (hand->player), expects) == NULL)
		g_error ("the hint says \"%s\", not \"%s\"", lcy_player_get_hint (hand->player), expects);
	hand->keys.use = TRUE;
	hold (hand, 0.1);
}

static LcyLoot *
loot(
	Hand *hand
){
	return lcy_session_get_loot (lcy_stage_get_session (hand->stage));
}

/* Searches the trailer and the shop, airs up the tires, and gets in and out of the truck. */
static void
test_loot(
	void
){
	Hand             hand;
	gdouble          waits;
	LrgMotorVehicle *truck;

	open_chapter (&hand, "loot");
	/* nothing goes on by itself while nobody has found the compressor */
	hold (&hand, 20.0);
	waits = hand.clock;
	g_assert_cmpfloat (waits, <, 16.1);
	g_assert_nonnull (lcy_chapter_get_gate (hand.chapter, hand.stage, hand.clock));
	walk (&hand, 9.0f, -5.0f, 0.4f);
	walk (&hand, 16.2f, -5.0f, 0.4f);
	press_use (&hand, "Delivery trailer");
	hold (&hand, 7.0);
	g_assert_cmpuint (lcy_loot_count (loot (&hand), "Survivor", "compressor"), ==, 1);
	g_assert_cmpfloat (hand.clock, >, waits + 5.0);
	walk (&hand, 8.6f, -5.0f, 0.4f);
	walk (&hand, 0.0f, -7.4f, 0.4f);
	walk (&hand, 0.0f, -10.0f, 0.4f);
	press_use (&hand, "Shop counter");
	hold (&hand, 6.0);
	g_assert_cmpuint (lcy_loot_count (loot (&hand), "Survivor", "muffs"), ==, 1);
	walk (&hand, 0.0f, -7.4f, 0.4f);
	walk (&hand, -1.2f, 5.0f, 0.5f);
	walk (&hand, -4.4f, 7.0f, 0.5f);
	press_use (&hand, "air up");
	hold (&hand, 18.0);
	truck = lrg_motor_vehicle_component_get_vehicle (LRG_MOTOR_VEHICLE_COMPONENT (lrg_entity3d_get_component (lrg_world3d_find_by_name (lcy_stage_get_world (hand.stage), "Truck"),
	                                                                                                          LRG_TYPE_MOTOR_VEHICLE_COMPONENT)));
	g_assert_cmpfloat (lrg_tire_get_pressure (lrg_motor_vehicle_get_tire (truck, 1, 1)), >, 235.0);
	/* to the door, in, and it is shut: nobody drives before that */
	press_use (&hand, "get in");
	hold (&hand, 0.5);
	g_assert_false (lcy_player_is_driving (hand.player));
	hold (&hand, 14.0);
	g_assert_true (lcy_player_is_driving (hand.player));
	press_use (&hand, "get out");
	hold (&hand, 5.0);
	g_assert_false (lcy_player_is_driving (hand.player));
	close_chapter (&hand);
}

/* Down the stairs, out at the back, along the fence; a wrong code, then the right one. */
static void
test_raid(
	void
){
	Hand         hand;
	LcyKeypad   *pad;
	const gchar *digit;
	gfloat       at[3];

	open_chapter (&hand, "raid");
	pad = lcy_session_get_keypad (lcy_stage_get_session (hand.stage), "BunkerPad");
	walk (&hand, 16.8f, 2.3f, 0.35f);
	walk (&hand, 21.8f, 2.1f, 0.25f);
	walk (&hand, 21.8f, 0.3f, 0.25f);
	walk (&hand, 21.3f, -0.7f, 0.25f);
	walk (&hand, 15.9f, -0.7f, 0.25f);
	walk (&hand, 15.7f, 0.6f, 0.25f);
	walk (&hand, 22.2f, 0.6f, 0.3f);
	/* somebody may have opened it */
	if (lrg_door_component_get_openness (LRG_DOOR_COMPONENT (lrg_entity3d_get_component (lrg_world3d_find_by_name (lcy_stage_get_world (hand.stage), "BackDoor"), LRG_TYPE_DOOR_COMPONENT))) < 0.5)
		press_use (&hand, "door");
	hold (&hand, 1.5);
	walk (&hand, 25.3f, 0.7f, 0.3f);
	walk (&hand, 27.0f, 3.9f, 0.3f);
	hand.keys.low = TRUE;
	walk (&hand, 61.0f, 4.0f, 0.5f);
	hand.keys.low = FALSE;
	walk (&hand, 62.9f, 0.95f, 0.25f);
	hold (&hand, 1.0);
	g_assert_nonnull (strstr (lcy_player_get_hint (hand.player), lcy_keypad_get_code (pad)));
	/* turns to the keypad, as the hint is there */
	walk (&hand, 63.7f, 0.9f, 0.55f);
	hold (&hand, 0.5);
	for (digit = "0000"; *digit != '\0'; digit++)
	{
		hand.keys.digit = *digit;
		hold (&hand, 0.25);
	}
	hold (&hand, 3.0);
	g_assert_false (lcy_keypad_is_open (pad));
	for (digit = lcy_keypad_get_code (pad); *digit != '\0'; digit++)
	{
		hand.keys.digit = *digit;
		hold (&hand, 0.25);
	}
	hold (&hand, 6.0);
	g_assert_true (lcy_keypad_is_open (pad));
	walk (&hand, 63.0f, 0.1f, 0.25f);
	walk (&hand, 66.8f, 0.0f, 0.4f);
	hold (&hand, 1.0);
	lcy_actor_get_position (hand.self, at);
	g_assert_cmpfloat (at[0], >, 66.0f);
	g_assert_null (lcy_chapter_get_gate (hand.chapter, hand.stage, hand.clock));
	close_chapter (&hand);
}

/* Drives to the pumps with four keys, gets out, and shoots with the mouse. */
static void
test_station(
	void
){
	Hand         hand;
	LrgEntity3D *truck;
	LcySession  *session;
	gfloat       at[3];
	gfloat       q[4];
	guint        before;
	guint        i;

	open_chapter (&hand, "station");
	truck = lrg_world3d_find_by_name (lcy_stage_get_world (hand.stage), "Truck");
	session = lcy_stage_get_session (hand.stage);
	hold (&hand, 0.5);
	g_assert_true (lcy_player_is_driving (hand.player));
	for (i = 0; i < 45 * 60; i++)
	{
		static const gfloat way[][2] = { { -60.0f, 18.5f }, { -40.0f, 18.0f }, { -28.0f, 15.0f }, { -18.0f, 11.0f }, { -6.0f, 9.0f } };
		guint               next = 0;
		gfloat              ahead;
		gfloat              turn;

		lrg_entity3d_get_world_position (truck, at);
		lrg_entity3d_get_world_rotation (truck, q);
		while (next < 4 && way[next][0] < at[0] + 5.0f)
			next++;
		if (at[0] > -12.0f)
			break;
		ahead = atan2f (-2.0f * (q[0] * q[2] - q[3] * q[1]), 1.0f - 2.0f * (q[1] * q[1] + q[2] * q[2]));
		turn = remainderf (atan2f (-(way[next][1] - at[2]), way[next][0] - at[0]) - ahead, 2.0f * (gfloat)G_PI);
		hand.keys.right = turn > 0.04f ? -1.0f : turn < -0.04f ? 1.0f : 0.0f;
		/* lets go now and then, as somebody in a yard does */
		hand.keys.ahead = at[0] > -45.0f && i % 60 >= 24 ? 0.0f : 1.0f;
		hold (&hand, 1.0 / 60.0);
	}
	g_test_message ("drove to %.1f %.1f in %.0f s", (gdouble)at[0], (gdouble)at[2], i / 60.0);
	g_assert_cmpint (i, <, 45 * 60);
	hand.keys.right = 0.0f;
	hand.keys.ahead = -1.0f;
	hold (&hand, 1.2);
	hand.keys.ahead = 0.0f;
	hand.keys.low = TRUE;
	hold (&hand, 1.5);
	hand.keys.low = FALSE;
	press_use (&hand, "get out");
	hold (&hand, 2.5);
	g_assert_false (lcy_player_is_driving (hand.player));
	/* whoever is nearest is shot at, until nobody comes any more */
	before = lcy_session_count (session, "infected");
	for (i = 0; i < 60 * 60 && hand.clock < 58.0; i++)
	{
		LcyView  view;
		LcyActor *foe = NULL;
		gfloat   best = 40.0f;
		gfloat   turn;
		gfloat   tilt;
		guint    k;

		lcy_actor_get_position (hand.self, at);
		for (k = 0; k < lcy_session_get_n_actors (session); k++)
		{
			LcyActor *one = lcy_session_get_nth (session, k);
			gfloat    there[3];

			if (!lcy_session_is_awake (session, k) || lcy_actor_is_down (one))
				continue;
			lcy_actor_get_position (one, there);
			if (hypotf (there[0] - at[0], there[2] - at[2]) < best)
			{
				best = hypotf (there[0] - at[0], there[2] - at[2]);
				foe = one;
			}
		}
		hand.keys.aim = foe != NULL;
		hand.keys.fire = FALSE;
		hand.keys.turn = hand.keys.tilt = 0.0f;
		if (foe != NULL)
		{
			gfloat there[3];

			lcy_actor_get_position (foe, there);
			there[1] += 1.2f;
			lcy_player_look (hand.player, &view);
			turn = remainderf (atan2f (-(there[2] - view.eye[2]), there[0] - view.eye[0]) - atan2f (-(view.target[2] - view.eye[2]), view.target[0] - view.eye[0]), 2.0f * (gfloat)G_PI);
			tilt = atan2f (there[1] - view.eye[1], hypotf (there[0] - view.eye[0], there[2] - view.eye[2])) - atan2f (view.target[1] - view.eye[1], hypotf (view.target[0] - view.eye[0], view.target[2] - view.eye[2]));
			hand.keys.turn = CLAMP (-turn * 57.3f, -6.0f, 6.0f);
			hand.keys.tilt = CLAMP (tilt * 57.3f, -4.0f, 4.0f);
			hand.keys.fire = fabsf (turn) < 0.03f && fabsf (tilt) < 0.03f && i % 40 < 20;
		}
		hold (&hand, 1.0 / 60.0);
	}
	g_test_message ("%u of %u infected are left after %.0f s, the player has %.0f", lcy_session_count (session, "infected"), before, hand.clock, (gdouble)lcy_actor_get_health (hand.self));
	g_assert_cmpuint (lcy_session_count (session, "infected"), ==, 0);
	g_assert_false (lcy_actor_is_down (hand.self));
	close_chapter (&hand);
}

/* A truck whose engine is off goes nowhere, but a winch that is hooked to a tree pulls it there. */
static void
test_winch(
	void
){
	Hand                      hand;
	LrgVehicleWinchComponent *winch;
	LrgEntity3D              *truck;
	gfloat                    before[3];
	gfloat                    after[3];
	gfloat                    out;
	gfloat                    left;
	gfloat                    alone;
	gfloat                    tension = 0.0f;
	gboolean                  hooked = FALSE;
	guint                     i;

	open_chapter (&hand, "lake");
	truck = lrg_world3d_find_by_name (lcy_stage_get_world (hand.stage), "Truck");
	hold (&hand, 1.0);
	/* a turn towards the trees beside the track */
	hand.keys.ahead = 1.0f;
	hand.keys.right = 1.0f;
	hold (&hand, 3.0);
	hand.keys.ahead = hand.keys.right = 0.0f;
	hand.keys.low = TRUE;
	hold (&hand, 2.0);
	/* its bumper is at a trunk now: there is no rope through that to the next one */
	hand.keys.winch = TRUE;
	hold (&hand, 0.1);
	g_assert_null (lcy_player_get_winch (hand.player));
	hand.keys.low = FALSE;
	hand.keys.ahead = -1.0f;
	hold (&hand, 2.5);
	hand.keys.ahead = 0.0f;
	hand.keys.low = TRUE;
	hold (&hand, 2.0);
	/* without its engine the wheels do not get it away from there */
	g_object_set (lrg_entity3d_get_component (truck, LRG_TYPE_MOTOR_VEHICLE_COMPONENT), "ignition", FALSE, NULL);
	hand.keys.low = FALSE;
	hold (&hand, 3.0);
	lrg_entity3d_get_world_position (truck, before);
	hand.keys.ahead = 1.0f;
	hold (&hand, 10.0);
	hand.keys.ahead = 0.0f;
	lrg_entity3d_get_world_position (truck, after);
	alone = hypotf (after[0] - before[0], after[2] - before[2]);
	hand.keys.winch = TRUE;
	hold (&hand, 0.1);
	winch = lcy_player_get_winch (hand.player);
	g_assert_nonnull (winch);
	g_object_get (winch, "hooked", &hooked, "out", &out, NULL);
	g_assert_true (hooked);
	lrg_entity3d_get_world_position (truck, before);
	hand.keys.ahead = 1.0f;
	for (i = 0; i < 20; i++)
	{
		gfloat now;

		hold (&hand, 0.5);
		g_object_get (winch, "tension", &now, NULL);
		tension = MAX (tension, now);
	}
	lrg_entity3d_get_world_position (truck, after);
	g_object_get (winch, "out", &left, NULL);
	g_test_message ("%.1f m of rope, then %.1f; at most %.0f N; the truck went %.2f m, and %.2f without it", (gdouble)out, (gdouble)left, (gdouble)tension,
	                (gdouble)hypotf (after[0] - before[0], after[2] - before[2]), (gdouble)alone);
	g_assert_cmpfloat (alone, <, 0.2f);
	g_assert_cmpfloat (left, <, out - 1.0f);
	g_assert_cmpfloat (tension, >, 1000.0f);
	g_assert_cmpfloat (hypotf (after[0] - before[0], after[2] - before[2]), >, alone + 1.0f);
	hand.keys.ahead = 0.0f;
	hand.keys.winch = TRUE;
	hold (&hand, 0.1);
	g_object_get (winch, "hooked", &hooked, NULL);
	g_assert_false (hooked);
	close_chapter (&hand);
}

/* On a slow machine one look at the keys lasts for several steps: pressed once is once. */
static void
test_once(
	void
){
	LcyKeys keys = { 0 };

	keys.ahead = 1.0f;
	keys.aim = keys.fire = keys.run = TRUE;
	keys.turn = keys.tilt = 3.0f;
	keys.use = keys.lamp = keys.winch = TRUE;
	keys.digit = '7';
	lcy_keys_let_go (&keys);
	g_assert_false (keys.use || keys.lamp || keys.winch);
	g_assert_cmpint (keys.digit, ==, 0);
	g_assert_cmpfloat (keys.turn, ==, 0.0f);
	g_assert_cmpfloat (keys.tilt, ==, 0.0f);
	g_assert_cmpfloat (keys.ahead, ==, 1.0f);
	g_assert_true (keys.aim && keys.fire && keys.run);
}

/* All chapters of the demo are there, and can be given over to somebody. */
static void
test_chapters(
	void
){
	const gchar *const *names = lcy_play_list_chapters ();
	g_autofree gchar   *data = lcy_data_folder ();
	guint               i;

	for (i = 0; names[i] != NULL; i++)
	{
		g_autoptr(LcyChapter) chapter = NULL;
		g_autoptr(GError)     error = NULL;
		g_autofree gchar     *file = g_strconcat (names[i], ".chapter.yaml", NULL);
		g_autofree gchar     *path = g_build_filename (data, "chapters", file, NULL);

		chapter = lcy_chapter_new_from_file (path, &error);
		g_assert_no_error (error);
		g_assert_cmpfloat (lcy_chapter_get_length (chapter), >, 20.0);
	}
	g_assert_cmpuint (i, ==, 7);
}

int
main(
	int    argc,
	char **argv
){
	g_test_init (&argc, &argv, NULL);
	g_test_add_func ("/player/loot", test_loot);
	g_test_add_func ("/player/raid", test_raid);
	g_test_add_func ("/player/station", test_station);
	g_test_add_func ("/player/winch", test_winch);
	g_test_add_func ("/player/once", test_once);
	g_test_add_func ("/player/chapters", test_chapters);
	return g_test_run ();
}
