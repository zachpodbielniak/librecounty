/* lcy-play.c - the demo, played
 *
 * Copyright 2027 Zach Podbielniak
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "lcy-play.h"

#include <math.h>
#include <raylib.h>
#include <rlgl.h>
#include <string.h>

/* seconds between going down and beginning again */
#define MOURNS (3.5)

static const gchar *const chapters[] = { "lake", "station", "loot", "night", "farm", "raid", "bunker", NULL };

const gchar *const *
lcy_play_list_chapters(
	void
){
	return chapters;
}

void
lcy_play_set_quality(
	LcyStage  *stage,
	LcyConfig *config
){
	static const gchar *const looks[] = {
		"auto-exposure", "exposure-compensation", "min-exposure", "max-exposure", "adaptation-to-light", "adaptation-to-dark", "tone-map"
	};
	const LcyVideo             *video = lcy_config_get_video (config);
	LrgEnvironment             *around;
	LrgRenderQuality           *place;
	guint                       i;
	g_autoptr(LrgRenderQuality) quality = NULL;
	GEnumClass                 *levels;
	GEnumValue                 *level;

	levels = (GEnumClass *)g_type_class_ref (LRG_TYPE_RENDER_QUALITY_LEVEL);
	level = g_enum_get_value_by_nick (levels, video->quality);
	quality = lrg_render_quality_new (level != NULL ? (LrgRenderQualityLevel)level->value : LRG_RENDER_QUALITY_LEVEL_MEDIUM);
	g_object_set (quality, "dynamic-resolution", video->dynamic_resolution, "min-render-scale", 0.5f,
	              "target-frame-time", (gfloat)video->frame_time, "ray-tracing", FALSE, NULL);
	/* how bright a place is and how its colours are belongs to the place, and not to the
	 * speed of a machine: a night is as dark for everybody */
	around = lrg_world3d_get_environment (lcy_stage_get_world (stage));
	place = around != NULL ? lrg_environment_get_render_quality (around) : NULL;
	for (i = 0; place != NULL && i < G_N_ELEMENTS (looks); i++)
	{
		g_auto(GValue) value = G_VALUE_INIT;

		g_object_get_property (G_OBJECT (place), looks[i], &value);
		g_object_set_property (G_OBJECT (quality), looks[i], &value);
	}
	lrg_world3d_renderer_set_quality (lcy_stage_get_renderer (stage), quality);
	/* waves round whoever listens cost a third of a step: films and fast machines have them */
	if (level == NULL || level->value < LRG_RENDER_QUALITY_LEVEL_HIGH)
	{
		LrgEntity3D  *air = lrg_world3d_find_by_name (lcy_stage_get_world (stage), "Air");
		LrgComponent *sound = air != NULL ? lrg_entity3d_get_component (air, LRG_TYPE_AIR_SOUND_COMPONENT) : NULL;

		if (sound != NULL)
			g_object_set (sound, "live-cell", 0.0f, NULL);
	}
	g_type_class_unref (levels);
}

static void
read_keys(
	LcyKeys           *keys,
	const LcyControls *controls
){
	const Vector2 mouse = GetMouseDelta ();
	gint          key;

	memset (keys, 0, sizeof *keys);
	keys->right = (IsKeyDown (KEY_D) || IsKeyDown (KEY_RIGHT) ? 1.0f : 0.0f) - (IsKeyDown (KEY_A) || IsKeyDown (KEY_LEFT) ? 1.0f : 0.0f);
	keys->ahead = (IsKeyDown (KEY_W) || IsKeyDown (KEY_UP) ? 1.0f : 0.0f) - (IsKeyDown (KEY_S) || IsKeyDown (KEY_DOWN) ? 1.0f : 0.0f);
	keys->turn = mouse.x * (gfloat)controls->mouse;
	keys->tilt = mouse.y * (gfloat)controls->mouse * (controls->invert ? 1.0f : -1.0f);
	keys->aim = IsMouseButtonDown (MOUSE_BUTTON_RIGHT);
	keys->fire = IsMouseButtonDown (MOUSE_BUTTON_LEFT);
	keys->run = IsKeyDown (KEY_LEFT_SHIFT);
	keys->low = IsKeyDown (KEY_LEFT_CONTROL) || IsKeyDown (KEY_C) || IsKeyDown (KEY_SPACE);
	keys->use = IsKeyPressed (KEY_E);
	keys->lamp = IsKeyPressed (KEY_L) || IsKeyPressed (KEY_F);
	keys->winch = IsKeyPressed (KEY_R);
	keys->glasses = IsKeyDown (KEY_B);
	while ((key = GetCharPressed ()) != 0)
		if ((key >= '0' && key <= '9') || key == '*')
			keys->digit = (gchar)key;
}

static void
say_wait(
	GrlWindow   *window,
	LcyHud      *hud,
	const gchar *name,
	gint         width,
	gint         height
){
	g_autofree gchar *text = NULL;

	text = g_strdup_printf ("%s ...", name);
	grl_window_begin_drawing (window);
	ClearBackground (BLACK);
	lcy_hud_draw_hint (hud, text, width, height);
	grl_window_end_drawing (window);
}

void
lcy_keys_let_go(
	LcyKeys *keys
){
	g_return_if_fail (keys != NULL);

	keys->turn = keys->tilt = 0.0f;
	keys->use = keys->lamp = keys->winch = FALSE;
	keys->digit = '\0';
}

gboolean
lcy_play_step(
	LcyChapter     *chapter,
	LcyStage       *stage,
	LcyPlayer      *player,
	const LcyKeys  *keys,
	gdouble        *clock,
	GError        **error
){
	const gdouble before = *clock;

	/* cues of the beginning need a level that has made one step */
	if (before == 0.0)
		lcy_stage_step (stage);
	if (lcy_chapter_get_gate (chapter, stage, before) == NULL)
		*clock += 1.0 / 60.0;
	if (!lcy_chapter_play (chapter, stage, before, *clock, error))
		return FALSE;
	lcy_player_step (player, keys, LCY_STEP);
	lcy_stage_step (stage);
	return TRUE;
}

/* One chapter.  @again: whether it is to be begun anew; @over: whether the window was closed. */
static gboolean
play_chapter(
	GrlWindow    *window,
	LcyConfig    *config,
	LcyHud       *hud,
	const gchar  *name,
	guint32       seed,
	LcyLoot     **owned,
	gint          width,
	gint          height,
	gboolean     *again,
	gboolean     *over,
	GError      **error
){
	g_autoptr(LcyChapter) chapter = NULL;
	g_autoptr(LcyStage)   stage = NULL;
	g_autoptr(LcyPlayer)  player = NULL;
	g_autofree gchar     *data = NULL;
	g_autofree gchar     *file = NULL;
	g_autofree gchar     *path = NULL;
	const LcyAudio       *audio = lcy_config_get_audio (config);
	LcySession           *session;
	LcyActor             *self;
	LcyKeys               keys;
	const gchar          *ears;
	gdouble               began;
	gdouble               clock;
	gdouble               down = 0.0;
	gboolean              drawn = TRUE;
	guint                 i;

	*again = FALSE;
	data = lcy_data_folder ();
	file = g_strconcat (name, ".chapter.yaml", NULL);
	path = g_build_filename (data != NULL ? data : ".", "chapters", file, NULL);
	chapter = lcy_chapter_new_from_file (path, error);
	if (chapter == NULL)
		return FALSE;
	stage = lcy_stage_new (lcy_chapter_get_level (chapter), TRUE, error);
	if (stage == NULL || !lcy_chapter_populate (chapter, stage, lcy_config_get_rules (config), seed, error))
		return FALSE;
	lcy_play_set_quality (stage, config);
	ears = lcy_chapter_get_ears (chapter);
	session = lcy_stage_get_session (stage);
	self = session != NULL && ears != NULL ? lcy_session_get_actor (session, ears) : NULL;
	if (session != NULL && *owned != NULL)
		lcy_loot_take_along (lcy_session_get_loot (session), *owned);
	player = lcy_player_new (stage, chapter, self != NULL ? ears : NULL, "Truck");
	clock = 0.0;
	began = GetTime ();
	for (i = 0; clock < lcy_chapter_get_length (chapter); i++)
	{
		const gchar *gate;
		const gchar *said;
		const gchar *who = NULL;
		const gchar *below = NULL;
		const gchar *card;
		gfloat       shows = 0.0f;
		gdouble      behind;
		LcyView      view;

		if (grl_window_should_close (window))
		{
			*over = TRUE;
			break;
		}
		/* the window has looked at its keys since the last step only if a picture was drawn */
		if (drawn)
			read_keys (&keys, lcy_config_get_controls (config));
		else
			lcy_keys_let_go (&keys);
		drawn = FALSE;
		gate = lcy_chapter_get_gate (chapter, stage, clock);
		if (!lcy_play_step (chapter, stage, player, &keys, &clock, error))
			return FALSE;
		memset (&view, 0, sizeof view);
		lcy_player_look (player, &view);
		lcy_stage_listen (stage, view.eye, view.target);
		if (i % 30 == 0)
			lcy_stage_set_ears (stage, (gfloat)audio->hearing, (gfloat)audio->ringing,
			                    self != NULL && lcy_loot_count (lcy_session_get_loot (session), ears, "muffs") > 0);
		if (self != NULL && lcy_actor_is_down (self))
		{
			down += 1.0 / 60.0;
			if (down > MOURNS)
			{
				*again = TRUE;
				break;
			}
		}
		/* too slow to catch up: the clock of the game waits, and not the player */
		behind = GetTime () - began - (gdouble)(i + 1u) / 60.0;
		if (behind > 0.25)
			began += behind - 0.25;
		if (behind > 1.0 / 60.0)
			continue;
		drawn = TRUE;
		grl_window_begin_drawing (window);
		lcy_stage_draw (stage, &view, NULL, width, height);
		if (lcy_player_has_glasses_up (player))
			lcy_hud_draw_binoculars (hud, width, height);
		if (self != NULL)
		{
			lcy_hud_draw_hurt (hud, lcy_actor_get_health (self), lcy_stage_get_hearing_loss (stage), width, height);
			if (lcy_actor_is_searching (self))
			{
				gfloat at[3];
				gint   box;

				lcy_actor_get_position (self, at);
				box = lcy_loot_find_near (lcy_session_get_loot (session), at);
				if (box >= 0)
					lcy_hud_draw_loot (hud, lcy_session_get_loot (session), (guint)box, width, height);
			}
			if (keys.aim && !lcy_player_is_driving (player))
				DrawCircleLines (width / 2, height / 2, (gfloat)height * 0.006f, (Color) { 230, 230, 220, 170 });
		}
		if (clock < 1.0)
			DrawRectangle (0, 0, width, height, (Color) { 0, 0, 0, (guchar)(255.0f * lcy_chapter_get_darkness (chapter, clock)) });
		card = lcy_chapter_get_card (chapter, clock, &below, &shows);
		if (card != NULL)
			lcy_hud_draw_card (hud, card, below, shows, width, height);
		said = lcy_chapter_get_subtitle (chapter, clock, &who);
		if (said != NULL)
			lcy_hud_draw_subtitle (hud, who, said, width, height);
		else if (gate != NULL)
			lcy_hud_draw_subtitle (hud, NULL, gate, width, height);
		lcy_hud_draw_hint (hud, lcy_player_get_hint (player) != NULL ? lcy_player_get_hint (player)
		                   : lcy_player_is_driving (player) ? "W A S D drive   Space hand brake   Shift low range   L lamps   mouse looks"
		                                                    : "W A S D walk   Shift run   Ctrl low   right button aim   left button fire   L light   B binoculars", width, height);
		rlDrawRenderBatchActive ();
		grl_window_end_drawing (window);
	}
	if (session != NULL && !*again)
	{
		if (*owned != NULL)
			g_object_unref (*owned);
		*owned = (LcyLoot *)g_object_ref (lcy_session_get_loot (session));
	}
	return TRUE;
}

gboolean
lcy_play_demo(
	GrlWindow    *window,
	LcyConfig    *config,
	const gchar  *first,
	guint32       seed,
	gint          width,
	gint          height,
	GError      **error
){
	g_autoptr(LcyHud)  hud = NULL;
	g_autoptr(LcyLoot) owned = NULL;
	g_autofree gchar  *data = NULL;
	gboolean           over = FALSE;
	guint              i;

	data = lcy_data_folder ();
	hud = lcy_hud_new (data != NULL ? data : ".", height, error);
	if (hud == NULL)
		return FALSE;
	for (i = 0; first != NULL && chapters[i] != NULL && !g_str_equal (chapters[i], first); i++)
		;
	if (chapters[i] == NULL)
	{
		g_set_error (error, G_IO_ERROR, G_IO_ERROR_NOT_FOUND, "the demo has no chapter %s", first);
		return FALSE;
	}
	DisableCursor ();
	while (chapters[i] != NULL && !over)
	{
		gboolean again = FALSE;

		say_wait (window, hud, chapters[i], width, height);
		if (!play_chapter (window, config, hud, chapters[i], seed, &owned, width, height, &again, &over, error))
			return FALSE;
		if (!again)
			i++;
	}
	EnableCursor ();
	return TRUE;
}
