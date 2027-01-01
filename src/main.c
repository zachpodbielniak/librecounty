/* main.c - librecounty
 *
 * Copyright 2027 Zach Podbielniak
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "lcy-stage.h"

#include <raylib.h>
#include <rlgl.h>
#include <stdlib.h>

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

/* What is on a canvas, into a PNG. */
static gboolean
save_canvas(
	GrlRenderTexture *canvas,
	const gchar      *path
){
	g_autoptr(GrlTexture) texture = NULL;
	Image                 image;
	gboolean              written;

	texture = grl_render_texture_get_texture (canvas);
	image = LoadImageFromTexture (*(const Texture2D *)grl_texture_get_handle (texture));
	ImageFlipVertical (&image);
	ImageFormat (&image, PIXELFORMAT_UNCOMPRESSED_R8G8B8);
	written = ExportImage (image, path);
	UnloadImage (image);
	return written;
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
	return save_canvas (canvas, path);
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
	g_auto(GStrv)               shots = NULL;
	g_autofree gchar           *level = NULL;
	g_autofree gchar           *shot = NULL;
	g_autofree gchar           *eye = NULL;
	g_autofree gchar           *target = NULL;
	g_autofree gchar           *car = NULL;
	gdouble                     fov = 45.0;
	gdouble                     pressure = 0.0;
	gdouble                     bulge = 1.0;
	gint                        width = 1920;
	gint                        height = 1080;
	gint                        frames = 90;
	gboolean                    license = FALSE;
	gboolean                    lights = FALSE;
	gboolean                    version = FALSE;
	gboolean                    hidden;
	LcyView                     view = { { 7.0f, 2.2f, 6.0f }, { 0.0f, 1.0f, 0.0f }, 45.0f, FALSE };
	gint                        i;
	const GOptionEntry          entries[] = {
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

	hidden = shot != NULL || shots != NULL;
	SetTraceLogLevel (LOG_WARNING);
	if (hidden && !grl_window_set_offscreen (TRUE))
		SetConfigFlags (FLAG_WINDOW_HIDDEN);
	window = grl_window_new (hidden ? 640 : width, hidden ? 360 : height, "librecounty");
	if (!IsWindowReady ())
	{
		g_printerr ("librecounty: nothing to draw on\n");
		return 1;
	}
	stage = lcy_stage_new (level != NULL ? level : "levels/truck.rlevel", TRUE, &error);
	if (stage == NULL)
	{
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
