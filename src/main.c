/* main.c - librecounty
 *
 * Copyright 2027 Zach Podbielniak
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "lcy-chapter.h"
#include "lcy-config.h"
#include "lcy-film.h"
#include "lcy-hud.h"
#include "lcy-intent.h"

#include <raylib.h>
#include <rlgl.h>
#include <GL/gl.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* "1,2,3" as three numbers; FALSE when it is something else */
static gboolean
read_point(
	const gchar *text,
	gfloat      *out
){
	g_auto(GStrv) parts = NULL;
	guint         i;

	if (text == NULL)
		return FALSE;
	parts = g_strsplit (text, ",", -1);
	if (g_strv_length (parts) != 3)
		return FALSE;
	for (i = 0; i < 3; i++)
		out[i] = (gfloat)g_ascii_strtod (parts[i], NULL);
	return TRUE;
}

/* "FILE=EYE/TARGET/FOV", each place as X,Y,Z; the name of the file, or NULL */
static gchar *
read_shot(
	const gchar *text,
	LcyView     *view
){
	g_auto(GStrv) halves = NULL;
	g_auto(GStrv) parts = NULL;

	halves = g_strsplit (text, "=", 2);
	if (g_strv_length (halves) != 2)
		return NULL;
	parts = g_strsplit (halves[1], "/", -1);
	if (g_strv_length (parts) != 3 || !read_point (parts[0], view->eye) || !read_point (parts[1], view->target))
		return NULL;
	view->fov = (gfloat)g_ascii_strtod (parts[2], NULL);
	view->cut = TRUE;
	return view->fov > 1.0f ? g_strdup (halves[0]) : NULL;
}

/* A picture of what goes on while it is taken: light and antialiasing settle over some frames. */
static gboolean
take_picture(
	GrlWindow        *window,
	LcyStage         *stage,
	LcyView          *view,
	GrlRenderTexture *canvas,
	const gchar      *path
){
	guint i;

	for (i = 0; i < 40; i++)
	{
		view->cut = i == 0;
		/* models come with the first frame, and what bends them with the steps after it */
		lrg_world3d_step (lcy_stage_get_world (stage), LCY_STEP);
		grl_window_begin_drawing (window);
		lcy_stage_draw (stage, view, canvas, 0, 0);
		grl_window_end_drawing (window);
	}
	return lcy_film_save_canvas (canvas, path);
}

/* How a chapter is shown. */
typedef struct
{
	const gchar *film;      /* a file, or NULL */
	const gchar *stills;    /* a folder, or NULL */
	gdouble      every;     /* seconds from one still to the next */
	gdouble      from;
	gdouble      until;     /* 0: to the end */
	guint        rate;      /* pictures a second */
	gboolean     mute;
	gboolean     report;    /* says where the cars are */
	gint         width;
	gint         height;
	gfloat       hearing;
	gfloat       ringing;
} Showing;

/* What a run of a chapter is for somebody who cannot see it. */
static void
report_people(
	LcySession *session,
	gdouble     time
){
	guint i;

	for (i = 0; i < lcy_session_get_n_actors (session); i++)
	{
		LcyActor *actor = lcy_session_get_nth (session, i);
		gfloat    at[3];

		lcy_actor_get_position (actor, at);
		g_print ("%6.1f s  %-10s %7.1f %6.2f %6.1f  %4.1f m/s  %3.0f%s\n", time, lcy_actor_get_name (actor), (gdouble)at[0], (gdouble)at[1], (gdouble)at[2],
		         (gdouble)lcy_actor_get_speed (actor), (gdouble)lcy_actor_get_health (actor), lcy_actor_is_down (actor) ? " down" : "");
	}
}

/* And the same of its cars. */
static void
report_cars(
	LrgWorld3D  *world,
	gdouble      time
){
	static const gchar *const names[] = { "Truck", "Lead" };
	guint                     i;

	for (i = 0; i < G_N_ELEMENTS (names); i++)
	{
		LrgEntity3D  *entity;
		LrgComponent *driver;
		LrgComponent *body;
		gfloat        at[3] = { 0.0f, 0.0f, 0.0f };
		gfloat        speed[3] = { 0.0f, 0.0f, 0.0f };
		gint          state = -1;

		entity = lrg_world3d_find_by_name (world, names[i]);
		if (entity == NULL)
			continue;
		lrg_entity3d_get_world_position (entity, at);
		body = lrg_entity3d_get_component (entity, LRG_TYPE_RIGID_BODY_COMPONENT);
		if (body != NULL)
			lrg_rigid_body_component_get_linear_velocity (LRG_RIGID_BODY_COMPONENT (body), speed);
		driver = lrg_entity3d_get_component (entity, LRG_TYPE_MOTOR_DRIVER_COMPONENT);
		if (driver != NULL)
			g_object_get (driver, "state", &state, NULL);
		g_print ("%6.1f s  %-6s %7.1f %6.2f %6.1f  %5.1f m/s  state %d\n", time, names[i], (gdouble)at[0], (gdouble)at[1], (gdouble)at[2],
		         (gdouble)hypotf (speed[0], speed[2]), state);
	}
}

/* The configuration of whoever plays, or that of the game.  Before anything runs. */
static LcyConfig *
load_config(
	const gchar  *given,
	GError      **error
){
	g_autofree gchar *data = NULL;
	g_autofree gchar *own = NULL;
	g_autofree gchar *shipped = NULL;
	g_autofree gchar *text = NULL;
	const gchar      *path;

	data = lcy_data_folder ();
	own = g_build_filename (g_get_user_config_dir (), "librecounty", "librecounty.yaml", NULL);
	shipped = g_build_filename (data != NULL ? data : ".", "librecounty.yaml", NULL);
	path = given != NULL ? given : g_file_test (own, G_FILE_TEST_IS_REGULAR) ? own : shipped;
	if (!g_file_get_contents (path, &text, NULL, error))
		return NULL;
	return lcy_config_new_from_data (text, path, error);
}

/* How good pictures look while somebody plays; films have what their level says. */
static void
use_quality(
	LcyStage       *stage,
	const LcyVideo *video
){
	g_autoptr(LrgRenderQuality) quality = NULL;
	GEnumClass                 *levels;
	GEnumValue                 *level;

	levels = (GEnumClass *)g_type_class_ref (LRG_TYPE_RENDER_QUALITY_LEVEL);
	level = g_enum_get_value_by_nick (levels, video->quality);
	quality = lrg_render_quality_new (level != NULL ? (LrgRenderQualityLevel)level->value : LRG_RENDER_QUALITY_LEVEL_MEDIUM);
	g_object_set (quality, "dynamic-resolution", video->dynamic_resolution, "min-render-scale", 0.5f,
	              "target-frame-time", (gfloat)video->frame_time, "ray-tracing", FALSE, NULL);
	lrg_world3d_renderer_set_quality (lcy_stage_get_renderer (stage), quality);
	g_type_class_unref (levels);
}

/* How long pictures take at some moments of a chapter, drawn as for somebody who plays. */
static gboolean
bench_chapter(
	GrlWindow   *window,
	LcyStage    *stage,
	LcyChapter  *chapter,
	gint         width,
	gint         height,
	GError     **error
){
	g_autoptr(GrlRenderTexture) canvas = NULL;
	LcyView                     view;
	gdouble                     length;
	guint                       last;
	guint                       i;
	guint                       n;
	gdouble                     steps;
	gdouble                     pictures;

	canvas = grl_render_texture_new (width, height);
	length = lcy_chapter_get_length (chapter);
	last = (guint)(length * 60.0);
	n = 0;
	steps = pictures = 0.0;
	for (i = 0; i < last; i++)
	{
		const gdouble time = (gdouble)i / 60.0;
		gdouble       began;

		if (i > 0 && !lcy_chapter_play (chapter, stage, i == 1 ? 0.0 : time, time + 1.0 / 60.0, error))
			return FALSE;
		began = GetTime ();
		lcy_stage_step (stage);
		steps += GetTime () - began;
		lcy_chapter_look (chapter, stage, time, 1.0 / 60.0, &view);
		/* two seconds of each ten, as 30 pictures a second */
		if (fmod (time, 10.0) < 8.0 || i % 2 != 0)
			continue;
		grl_window_begin_drawing (window);
		began = GetTime ();
		lcy_stage_draw (stage, &view, canvas, 0, 0);
		glFinish ();
		if (fmod (time, 10.0) >= 8.5)
		{
			pictures += GetTime () - began;
			n++;
		}
		grl_window_end_drawing (window);
		if (n == 44u)
		{
			g_print ("%5.1f s: %.1f ms a picture\n", time, 1000.0 * pictures / n);
			pictures = 0.0;
			n = 0;
		}
	}
	g_print ("%.2f ms a step\n", 1000.0 * steps / last);
	return TRUE;
}

/* The keys of somebody at the wheel; TRUE when one of them is down. */
static gboolean
read_drive_keys(
	LcyDriveIntent *intent
){
	memset (intent, 0, sizeof *intent);
	intent->ahead = (IsKeyDown (KEY_W) || IsKeyDown (KEY_UP) ? 1.0f : 0.0f) - (IsKeyDown (KEY_S) || IsKeyDown (KEY_DOWN) ? 1.0f : 0.0f);
	intent->steer = (IsKeyDown (KEY_D) || IsKeyDown (KEY_RIGHT) ? 1.0f : 0.0f) - (IsKeyDown (KEY_A) || IsKeyDown (KEY_LEFT) ? 1.0f : 0.0f);
	intent->hand_brake = IsKeyDown (KEY_SPACE);
	intent->slow = IsKeyDown (KEY_LEFT_SHIFT);
	return intent->ahead != 0.0f || intent->steer != 0.0f || intent->hand_brake;
}

/*
 * show_chapter:
 *
 * Plays a chapter by its cues.  Steps are as long as ever, whatever pictures are made of
 * them: a film, stills and a bare run see the same things happen.
 */
static gboolean
show_chapter(
	GrlWindow      *window,
	LcyStage       *stage,
	LcyChapter     *chapter,
	const Showing  *showing,
	GError        **error
){
	g_autoptr(LcyFilm)          film = NULL;
	g_autoptr(GrlRenderTexture) canvas = NULL;
	g_autoptr(LrgAudioMixer)    mixer = NULL;
	GrlRenderTexture           *on;
	LrgWorld3D                 *world;
	LrgEntity3D                *air;
	LcyView                     view;
	LcyDriveIntent              intent;
	LrgEntity3D                *truck;
	LrgComponent               *driver;
	gboolean                    by_hand = FALSE;
	gboolean                    bar = FALSE;
	g_autoptr(LcyHud)           hud = NULL;
	LcySession                 *session;
	LcyActor                   *ears;
	gdouble                     until;
	gdouble                     began;
	guint                       each;
	guint                       last;
	guint                       i;

	world = lcy_stage_get_world (stage);
	until = showing->until > 0.0 ? MIN (showing->until, lcy_chapter_get_length (chapter)) : lcy_chapter_get_length (chapter);
	last = (guint)(until * 60.0 + 0.5);
	each = showing->film != NULL ? 60u / showing->rate : 1u;
	if (IsWindowReady ())
	{
		g_autofree gchar *data = lcy_data_folder ();

		hud = lcy_hud_new (data, showing->height, error);
		if (hud == NULL)
			return FALSE;
	}
	if (showing->film != NULL)
	{
		film = lcy_film_new (showing->film, showing->width, showing->height, showing->rate, error);
		if (film == NULL)
			return FALSE;
	}
	else if (showing->stills != NULL)
		canvas = grl_render_texture_new (showing->width, showing->height);
	on = film != NULL ? lcy_film_get_canvas (film) : canvas;

	/* sound is worked out with the steps when a film is made, and by the clock when somebody listens */
	air = lrg_world3d_find_by_name (world, "Air");
	if (air != NULL && (film == NULL || showing->mute) && (on != NULL || showing->report))
		lrg_world3d_remove_entity (world, air);
	else if (air != NULL && film != NULL)
	{
		LrgComponent *sound;

		sound = lrg_entity3d_get_component (air, LRG_TYPE_AIR_SOUND_COMPONENT);
		mixer = lrg_audio_mixer_new (LCY_FILM_SOUND_RATE, 2);
		lrg_air_sound_component_set_mixer (LRG_AIR_SOUND_COMPONENT (sound), mixer);
		if (lrg_air_sound_component_get_sound (LRG_AIR_SOUND_COMPONENT (sound)) != NULL)
			lrg_air_sound_set_offline (lrg_air_sound_component_get_sound (LRG_AIR_SOUND_COMPONENT (sound)), TRUE);
	}

	truck = lrg_world3d_find_by_name (world, "Truck");
	driver = truck != NULL ? lrg_entity3d_get_component (truck, LRG_TYPE_MOTOR_DRIVER_COMPONENT) : NULL;
	session = lcy_stage_get_session (stage);
	ears = session != NULL && lcy_chapter_get_ears (chapter) != NULL ? lcy_session_get_actor (session, lcy_chapter_get_ears (chapter)) : NULL;
	began = window != NULL ? GetTime () : 0.0;
	/* who plays goes on after the last cue */
	for (i = 0; i < last || (on == NULL && window != NULL); i++)
	{
		const gdouble time = (gdouble)i / 60.0;
		gdouble       since;
		gboolean      seen;
		const gchar  *said;
		const gchar  *card;
		const gchar  *below = NULL;
		gfloat        shows = 0.0f;
		const gchar  *who;

		if (on == NULL && window != NULL && grl_window_should_close (window))
			break;
		/* what it does to tires and lamps is there after the first step */
		if (i > 0 && !lcy_chapter_play (chapter, stage, i == 1 ? 0.0 : time, time + 1.0 / 60.0, error))
			return FALSE;
		/* the first key takes the wheel, F gives it back */
		if (on == NULL && window != NULL && driver != NULL)
		{
			if (read_drive_keys (&intent) && !by_hand)
			{
				by_hand = TRUE;
				g_object_set (driver, "job", LRG_MOTOR_DRIVER_JOB_REST, NULL);
			}
			if (IsKeyPressed (KEY_F))
			{
				by_hand = FALSE;
				g_object_set (driver, "job", LRG_MOTOR_DRIVER_JOB_FOLLOW, NULL);
			}
			if (IsKeyPressed (KEY_L))
			{
				bar = !bar;
				(void)lcy_stage_light_all (stage, "Truck", "light-bar", bar);
				(void)lcy_stage_light_all (stage, "Truck", "pod-", bar);
			}
		}
		if (by_hand && !lcy_drive (truck, &intent, LCY_STEP))
			by_hand = FALSE;
		lcy_stage_step (stage);
		lcy_chapter_look (chapter, stage, time, 1.0 / 60.0, &view);
		if (ears != NULL)
		{
			gfloat at[3];
			gfloat to[3];

			/* who holds a rifle hears it from there */
			lcy_actor_get_eye (ears, at);
			to[0] = at[0] + cosf (lcy_actor_get_yaw (ears));
			to[1] = at[1];
			to[2] = at[2] - sinf (lcy_actor_get_yaw (ears));
			if (lcy_actor_get_car (ears) != NULL)
				lcy_stage_listen (stage, view.eye, view.target);
			else
				lcy_stage_listen (stage, at, to);
			if (i % 30 == 0)
				lcy_stage_set_ears (stage, showing->hearing, showing->ringing, lcy_loot_count (lcy_session_get_loot (session), lcy_actor_get_name (ears), "muffs") > 0);
		}
		else
			lcy_stage_listen (stage, view.eye, view.target);
		if (mixer != NULL)
		{
			gsize              n = 0;
			g_autofree gfloat *part = NULL;
			g_autofree gfloat *out = NULL;

			part = lrg_audio_mixer_render (mixer, LCY_FILM_SOUND_RATE / 60u, &n);
			out = g_new0 (gfloat, LCY_FILM_SOUND_RATE / 60u * 2u);
			if (part != NULL)
				memcpy (out, part, MIN (n, (gsize)(LCY_FILM_SOUND_RATE / 60u * 2u)) * sizeof *out);
			if (time >= showing->from && !lcy_film_add_sound (film, out, LCY_FILM_SOUND_RATE / 60u, error))
				return FALSE;
		}
		if (showing->report && i % 120 == 0)
		{
			report_cars (world, time);
			if (lcy_stage_get_session (stage) != NULL)
				report_people (lcy_stage_get_session (stage), time);
		}
		if (window == NULL || time < showing->from)
			continue;
		/* stills want some pictures before them, for light and antialiasing to settle */
		since = showing->every > 0.0 ? fmod (time - showing->from + 0.25, showing->every) : 0.0;
		if (on == NULL)
		{
			const gdouble behind = GetTime () - began - (gdouble)(i + 1u) / 60.0;

			/* too slow to catch up: the clock of the game waits, and not the player */
			if (behind > 0.25)
				began += behind - 0.25;
			if (behind > 1.0 / 60.0)
				continue;
		}
		seen = showing->stills != NULL && film == NULL ? since < 0.25 + 0.5 / 60.0 : showing->report ? FALSE : i % each == 0;
		if (!seen)
			continue;
		grl_window_begin_drawing (window);
		lcy_stage_draw (stage, &view, on, showing->width, showing->height);
		if (on != NULL)
			grl_render_texture_begin (on);
		if (lcy_chapter_is_through_glasses (chapter, time))
			lcy_hud_draw_binoculars (hud, showing->width, showing->height);
		if (ears != NULL)
		{
			lcy_hud_draw_hurt (hud, lcy_actor_get_health (ears), lcy_stage_get_hearing_loss (stage), showing->width, showing->height);
			if (lcy_actor_is_searching (ears))
			{
				gfloat at[3];
				gint   box;

				lcy_actor_get_position (ears, at);
				box = lcy_loot_find_near (lcy_session_get_loot (session), at);
				if (box >= 0)
					lcy_hud_draw_loot (hud, lcy_session_get_loot (session), (guint)box, showing->width, showing->height);
			}
		}
		/* who plays goes on after the film would have ended */
		if (on != NULL || time < 5.0)
			DrawRectangle (0, 0, showing->width, showing->height, (Color) { 0, 0, 0, (guchar)(255.0f * lcy_chapter_get_darkness (chapter, time)) });
		card = lcy_chapter_get_card (chapter, time, &below, &shows);
		if (card != NULL)
			lcy_hud_draw_card (hud, card, below, shows, showing->width, showing->height);
		said = lcy_chapter_get_subtitle (chapter, time, &who);
		if (on == NULL && i < 600u)
			lcy_hud_draw_hint (hud, "W A S D take the wheel   F gives it back   Space hand brake   Shift low range   L lamps", showing->width, showing->height);
		if (said != NULL)
			lcy_hud_draw_subtitle (hud, who, said, showing->width, showing->height);
		rlDrawRenderBatchActive ();
		if (on != NULL)
			grl_render_texture_end (on);
		if (film != NULL && !lcy_film_add_picture (film, error))
			return FALSE;
		if (film == NULL && showing->stills != NULL && since >= 0.25 - 0.5 / 60.0)
		{
			g_autofree gchar *path = NULL;

			path = g_strdup_printf ("%s/still-%05.1f.png", showing->stills, time);
			if (!lcy_film_save_canvas (canvas, path))
			{
				g_set_error (error, G_FILE_ERROR, G_FILE_ERROR_FAILED, "cannot write %s", path);
				return FALSE;
			}
		}
		grl_window_end_drawing (window);
	}
	return film == NULL || lcy_film_close (film, error);
}

int
main(
	int    argc,
	char **argv
){
	g_autoptr(GOptionContext)   context = NULL;
	g_autoptr(GError)           error = NULL;
	g_autoptr(GrlWindow)        window = NULL;
	g_autoptr(GrlRenderTexture) canvas = NULL;
	g_autoptr(LcyStage)         stage = NULL;
	g_autoptr(LcyChapter)       chapter = NULL;
	g_auto(GStrv)               shots = NULL;
	g_autofree gchar           *level = NULL;
	g_autofree gchar           *shot = NULL;
	g_autofree gchar           *eye = NULL;
	g_autofree gchar           *target = NULL;
	g_autofree gchar           *car = NULL;
	g_autofree gchar           *chapter_name = NULL;
	g_autofree gchar           *film = NULL;
	g_autofree gchar           *stills = NULL;
	Showing                     showing;
	gdouble                     every = 5.0;
	gdouble                     from = 0.0;
	gdouble                     until = 0.0;
	gint                        rate = 30;
	gboolean                    mute = FALSE;
	gboolean                    report = FALSE;
	gboolean                    bench = FALSE;
	g_autofree gchar           *config_path = NULL;
	g_autoptr(LcyConfig)        config = NULL;
	gdouble                     fov = 45.0;
	gdouble                     pressure = 0.0;
	gdouble                     bulge = 1.0;
	gint                        width = 0;
	gint                        height = 0;
	gint                        frames = 90;
	gboolean                    license = FALSE;
	gboolean                    lights = FALSE;
	gboolean                    version = FALSE;
	gboolean                    hidden;
	LcyView                     view = { { 7.0f, 2.2f, 6.0f }, { 0.0f, 1.0f, 0.0f }, 45.0f, FALSE };
	gint                        i;
	const GOptionEntry          entries[] = {
		{ "chapter", 'c', 0, G_OPTION_ARG_STRING, &chapter_name, "Play a chapter: lake", "NAME" },
		{ "film", 'f', 0, G_OPTION_ARG_FILENAME, &film, "Write it as a film with its sound", "FILE.mp4" },
		{ "stills", 0, 0, G_OPTION_ARG_FILENAME, &stills, "Write pictures along its way", "FOLDER" },
		{ "every", 0, 0, G_OPTION_ARG_DOUBLE, &every, "From one of them to the next (5)", "SECONDS" },
		{ "from", 0, 0, G_OPTION_ARG_DOUBLE, &from, "Begin the film or the pictures there", "SECONDS" },
		{ "until", 0, 0, G_OPTION_ARG_DOUBLE, &until, "And end there", "SECONDS" },
		{ "rate", 0, 0, G_OPTION_ARG_INT, &rate, "Pictures a second of a film: 30 or 60 (30)", "N" },
		{ "mute", 0, 0, G_OPTION_ARG_NONE, &mute, "A film without sound", NULL },
		{ "report", 0, 0, G_OPTION_ARG_NONE, &report, "Play without pictures and say where the cars are", NULL },
		{ "bench", 0, 0, G_OPTION_ARG_NONE, &bench, "Measure a chapter as it is drawn for who plays", NULL },
		{ "config", 0, 0, G_OPTION_ARG_FILENAME, &config_path, "Read this instead of librecounty.yaml", "FILE" },
		{ "level", 'l', 0, G_OPTION_ARG_FILENAME, &level, "A level below the data folder", "FILE" },
		{ "screenshot", 's', 0, G_OPTION_ARG_FILENAME, &shot, "Write a picture and end", "FILE.png" },
		{ "shot", 0, 0, G_OPTION_ARG_STRING_ARRAY, &shots, "Write a picture from there; may be given more than once", "FILE.png=EYE/TARGET/FOV" },
		{ "frames", 0, 0, G_OPTION_ARG_INT, &frames, "How many steps before the picture (90)", "N" },
		{ "eye", 0, 0, G_OPTION_ARG_STRING, &eye, "From where the picture is taken", "X,Y,Z" },
		{ "target", 0, 0, G_OPTION_ARG_STRING, &target, "What it looks at", "X,Y,Z" },
		{ "fov", 0, 0, G_OPTION_ARG_DOUBLE, &fov, "Field of view (45)", "DEGREES" },
		{ "car", 0, 0, G_OPTION_ARG_STRING, &car, "A vehicle that --lights and --pressure are for", "NAME" },
		{ "lights", 0, 0, G_OPTION_ARG_NONE, &lights, "All its lamps are on", NULL },
		{ "pressure", 0, 0, G_OPTION_ARG_DOUBLE, &pressure, "Air in its tires", "KPA" },
		{ "bulge", 0, 0, G_OPTION_ARG_DOUBLE, &bulge, "How far the sides of its tires go out (1)", "TIMES" },
		{ "width", 0, 0, G_OPTION_ARG_INT, &width, "Of the picture (1920)", "PIXELS" },
		{ "height", 0, 0, G_OPTION_ARG_INT, &height, "Of the picture (1080)", "PIXELS" },
		{ "version", 0, 0, G_OPTION_ARG_NONE, &version, "Show the version", NULL },
		{ "license", 0, 0, G_OPTION_ARG_NONE, &license, "Show the license", NULL },
		G_OPTION_ENTRY_NULL
	};

	context = g_option_context_new (NULL);
	g_option_context_add_main_entries (context, entries, NULL);
	g_option_context_set_summary (context, "An open world after the end of ours: scrounge, band together, get home before dark.");
	g_option_context_set_description (context, "Examples:\n"
	                                  "  librecounty --chapter lake\n"
	                                  "  librecounty --chapter lake --film lake.mp4 --width 960 --height 540\n"
	                                  "  librecounty --chapter lake --stills /tmp/lake --every 4\n"
	                                  "  librecounty --level levels/truck.rlevel --screenshot truck.png --eye 7,2,6 --target 0,1,0\n"
	                                  "  librecounty --level levels/truck.rlevel --car Truck --lights --pressure 100 --screenshot night.png\n");
	if (!g_option_context_parse (context, &argc, &argv, &error))
	{
		g_printerr ("librecounty: %s\n", error->message);
		return 2;
	}
	if (license)
	{
		g_print ("librecounty - an open world survival game\nCopyright 2027 Zach Podbielniak\n\n"
		         "This program is free software: you can redistribute it and/or modify\n"
		         "it under the terms of the GNU Affero General Public License as published by\n"
		         "the Free Software Foundation, either version 3 of the License, or\n"
		         "(at your option) any later version.\n");
		return 0;
	}
	if (version)
	{
		g_print ("librecounty %s\n", LCY_VERSION_STRING);
		return 0;
	}
	(void)read_point (eye, view.eye);
	(void)read_point (target, view.target);
	view.fov = (gfloat)fov;

	hidden = shot != NULL || shots != NULL || film != NULL || stills != NULL || bench;
	SetTraceLogLevel (LOG_WARNING);
	if (hidden && !grl_window_set_offscreen (TRUE))
		SetConfigFlags (FLAG_WINDOW_HIDDEN);
	config = load_config (config_path, &error);
	if (config == NULL)
	{
		g_printerr ("librecounty: %s\n", error->message);
		return 1;
	}
	/* who plays has the window that the configuration says, unless the command does */
	if (width <= 0)
		width = chapter_name != NULL && (!hidden || bench) ? lcy_config_get_video (config)->width : 1920;
	if (height <= 0)
		height = chapter_name != NULL && (!hidden || bench) ? lcy_config_get_video (config)->height : 1080;
	memset (&showing, 0, sizeof showing);
	showing.film = film;
	showing.hearing = (gfloat)lcy_config_get_audio (config)->hearing;
	showing.ringing = (gfloat)lcy_config_get_audio (config)->ringing;
	showing.stills = stills;
	showing.every = MAX (every, 0.5);
	showing.from = from;
	showing.until = until;
	showing.rate = rate == 60 ? 60u : 30u;
	showing.mute = mute;
	showing.report = report;
	showing.width = width;
	showing.height = height;
	if (chapter_name != NULL)
	{
		g_autofree gchar *data = NULL;
		g_autofree gchar *name = NULL;
		g_autofree gchar *path = NULL;

		data = lcy_data_folder ();
		name = g_strconcat (chapter_name, ".chapter.yaml", NULL);
		path = g_build_filename (data != NULL ? data : ".", "chapters", name, NULL);
		chapter = lcy_chapter_new_from_file (path, &error);
		if (chapter == NULL)
		{
			g_printerr ("librecounty: %s\n", error->message);
			return 1;
		}
		if (report && film == NULL && stills == NULL)
		{
			stage = lcy_stage_new (lcy_chapter_get_level (chapter), FALSE, &error);
			if (stage == NULL || !lcy_chapter_populate (chapter, stage, lcy_config_get_rules (config), 7, &error) || !show_chapter (NULL, stage, chapter, &showing, &error))
			{
				g_printerr ("librecounty: %s\n", error->message);
				return 1;
			}
			return EXIT_SUCCESS;
		}
	}
	window = grl_window_new (hidden ? 640 : width, hidden ? 360 : height, "librecounty");
	if (!IsWindowReady ())
	{
		g_printerr ("librecounty: nothing to draw on\n");
		return 1;
	}
	stage = lcy_stage_new (chapter != NULL ? lcy_chapter_get_level (chapter) : level != NULL ? level : "levels/truck.rlevel", TRUE, &error);
	if (stage == NULL)
	{
		g_printerr ("librecounty: %s\n", error->message);
		return 1;
	}
	if (chapter != NULL)
	{
		if (!lcy_chapter_populate (chapter, stage, lcy_config_get_rules (config), 7, &error))
		{
			g_printerr ("librecounty: %s\n", error->message);
			return 1;
		}
		if (!hidden || bench)
			use_quality (stage, lcy_config_get_video (config));
		if (bench ? bench_chapter (window, stage, chapter, width, height, &error) : show_chapter (window, stage, chapter, &showing, &error))
			return EXIT_SUCCESS;
		g_printerr ("librecounty: %s\n", error->message);
		return 1;
	}
	if (hidden)
		canvas = grl_render_texture_new (width, height);
	if (car != NULL)
	{
		LrgEntity3D              *entity;
		LrgMotorVehicleComponent *motor;
		LrgMotorVehicle          *vehicle;

		entity = lrg_world3d_find_by_name (lcy_stage_get_world (stage), car);
		motor = entity != NULL ? (LrgMotorVehicleComponent *)lrg_entity3d_get_component (entity, LRG_TYPE_MOTOR_VEHICLE_COMPONENT) : NULL;
		/* the vehicle is there after a step */
		lrg_world3d_step (lcy_stage_get_world (stage), LCY_STEP);
		vehicle = motor != NULL ? lrg_motor_vehicle_component_get_vehicle (motor) : NULL;
		if (vehicle == NULL)
		{
			g_printerr ("librecounty: there is no vehicle called %s\n", car);
			return 1;
		}
		for (i = 0; i < 4 && pressure > 0.0; i++)
			(void)lrg_tire_set_pressure (lrg_motor_vehicle_get_tire (vehicle, (guint)i / 2u, (guint)i % 2u), pressure);
		g_object_set (motor, "tires-bulge", (gfloat)bulge, NULL);
		if (lights)
		{
			g_object_set (motor, "lights", LRG_CAR_LIGHTS_LOW, NULL);
			g_print ("%u lamps by hand\n", lcy_stage_light_all (stage, car, "light-bar", TRUE) + lcy_stage_light_all (stage, car, "pod-", TRUE));
		}
	}
	for (i = 0; hidden ? i < frames : !grl_window_should_close (window); i++)
	{
		lrg_world3d_step (lcy_stage_get_world (stage), LCY_STEP);
		if (hidden)
			continue;
		grl_window_begin_drawing (window);
		lcy_stage_draw (stage, &view, NULL, width, height);
		grl_window_end_drawing (window);
	}
	for (i = 0; hidden && i < (shot != NULL ? 1 : 0) + (gint)(shots != NULL ? g_strv_length (shots) : 0); i++)
	{
		g_autofree gchar *path = NULL;

		if (shot != NULL && i == 0)
			path = g_strdup (shot);
		else
			path = read_shot (shots[i - (shot != NULL ? 1 : 0)], &view);
		if (path == NULL)
		{
			g_printerr ("librecounty: --shot wants FILE.png=X,Y,Z/X,Y,Z/DEGREES\n");
			return 2;
		}
		if (!take_picture (window, stage, &view, canvas, path))
		{
			g_printerr ("librecounty: cannot write %s\n", path);
			return 1;
		}
	}
	g_clear_object (&stage);
	return EXIT_SUCCESS;
}
