/* lcy-film.c - pictures and sound into one file
 *
 * Copyright 2027 Zach Podbielniak
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 *
 * Pictures go to ffmpeg as they come.  Sound goes into a file beside the film: it
 * is ten times smaller than the pictures, and would fill the memory all the same.
 */

#include "lcy-film.h"

#include <glib/gstdio.h>
#include <raylib.h>

struct _LcyFilm
{
	GObject           parent_instance;

	gchar            *path;
	gchar            *silent;       /* its pictures, until the sound joins them */
	gchar            *wave;         /* its sound: 32 bit floats, two channels */
	GrlRenderTexture *canvas;
	GSubprocess      *encoder;
	GOutputStream    *sound;
	gsize             n_sound;      /* pairs of samples */
	gint              width;
	gint              height;
	guint             rate;
	guint             n_pictures;
	gboolean          steady;
};

G_DEFINE_FINAL_TYPE (LcyFilm, lcy_film, G_TYPE_OBJECT)

static void
lcy_film_dispose(
	GObject *object
){
	LcyFilm *self;

	self = LCY_FILM (object);
	/* one that was never closed is none */
	if (self->encoder != NULL)
		g_subprocess_force_exit (self->encoder);
	g_clear_object (&self->encoder);
	g_clear_object (&self->sound);
	g_clear_object (&self->canvas);
	G_OBJECT_CLASS (lcy_film_parent_class)->dispose (object);
}

static void
lcy_film_finalize(
	GObject *object
){
	LcyFilm *self;

	self = LCY_FILM (object);
	g_free (self->path);
	g_free (self->silent);
	g_free (self->wave);
	G_OBJECT_CLASS (lcy_film_parent_class)->finalize (object);
}

static void
lcy_film_class_init(
	LcyFilmClass *klass
){
	G_OBJECT_CLASS (klass)->dispose = lcy_film_dispose;
	G_OBJECT_CLASS (klass)->finalize = lcy_film_finalize;
}

static void
lcy_film_init(
	LcyFilm *self
){
	(void)self;
}

LcyFilm *
lcy_film_new(
	const gchar  *path,
	gint          width,
	gint          height,
	guint         rate,
	GError      **error
){
	g_autoptr(LcyFilm) self = NULL;
	g_autoptr(GFile)   wave = NULL;
	g_autofree gchar  *folder = NULL;
	g_autofree gchar  *size = NULL;
	g_autofree gchar  *speed = NULL;

	self = (LcyFilm *)g_object_new (LCY_TYPE_FILM, NULL);
	folder = g_path_get_dirname (path);
	(void)g_mkdir_with_parents (folder, 0755);
	self->path = g_strdup (path);
	self->silent = g_strconcat (path, ".pictures.mp4", NULL);
	self->wave = g_strconcat (path, ".f32", NULL);
	self->width = width;
	self->height = height;
	self->rate = rate;
	wave = g_file_new_for_path (self->wave);
	self->sound = (GOutputStream *)g_file_replace (wave, NULL, FALSE, G_FILE_CREATE_NONE, NULL, error);
	if (self->sound == NULL)
		return NULL;
	self->canvas = grl_render_texture_new (width, height);
	size = g_strdup_printf ("%dx%d", width, height);
	speed = g_strdup_printf ("%u", rate);
	self->encoder = g_subprocess_new (G_SUBPROCESS_FLAGS_STDIN_PIPE, error, "ffmpeg", "-loglevel", "error", "-y",
	                                  "-f", "rawvideo", "-pix_fmt", "rgba", "-s", size, "-r", speed, "-i", "-",
	                                  "-vf", "vflip", "-c:v", "libx264", "-preset", "medium", "-crf", "18",
	                                  "-pix_fmt", "yuv420p", "-movflags", "+faststart", self->silent, NULL);
	if (self->encoder == NULL)
		return NULL;
	return (LcyFilm *)g_steal_pointer (&self);
}

GrlRenderTexture *
lcy_film_get_canvas(
	LcyFilm *self
){
	g_return_val_if_fail (LCY_IS_FILM (self), NULL);
	return self->canvas;
}

/* The picture of a canvas, upside down as graphics chips keep it. */
static Image
read_canvas(
	GrlRenderTexture *canvas
){
	g_autoptr(GrlTexture) texture = NULL;

	texture = grl_render_texture_get_texture (canvas);
	return LoadImageFromTexture (*(const Texture2D *)grl_texture_get_handle (texture));
}

gboolean
lcy_film_add_picture(
	LcyFilm  *self,
	GError  **error
){
	Image    image;
	gboolean written;

	g_return_val_if_fail (LCY_IS_FILM (self) && self->encoder != NULL, FALSE);
	image = read_canvas (self->canvas);
	if (image.data == NULL || image.format != PIXELFORMAT_UNCOMPRESSED_R8G8B8A8)
	{
		UnloadImage (image);
		g_set_error_literal (error, G_IO_ERROR, G_IO_ERROR_FAILED, "no picture to be had of the canvas");
		return FALSE;
	}
	written = g_output_stream_write_all (g_subprocess_get_stdin_pipe (self->encoder), image.data,
	                                     (gsize)self->width * (gsize)self->height * 4u, NULL, NULL, error);
	UnloadImage (image);
	if (written)
		self->n_pictures++;
	return written;
}

gboolean
lcy_film_add_sound(
	LcyFilm       *self,
	const gfloat  *samples,
	guint          n_frames,
	GError       **error
){
	g_return_val_if_fail (LCY_IS_FILM (self) && self->sound != NULL, FALSE);
	self->n_sound += n_frames;
	return g_output_stream_write_all (self->sound, samples, (gsize)n_frames * 2u * sizeof *samples, NULL, NULL, error);
}

void
lcy_film_set_steady(
	LcyFilm  *self,
	gboolean  steady
){
	g_return_if_fail (LCY_IS_FILM (self));

	self->steady = steady;
}

gboolean
lcy_film_close(
	LcyFilm  *self,
	GError  **error
){
	g_autoptr(GSubprocess) join = NULL;
	g_autofree gchar      *filter = NULL;
	gboolean               good;

	g_return_val_if_fail (LCY_IS_FILM (self) && self->encoder != NULL, FALSE);
	good = g_output_stream_close (g_subprocess_get_stdin_pipe (self->encoder), NULL, error)
	       && g_subprocess_wait_check (self->encoder, NULL, error) && g_output_stream_close (self->sound, NULL, error);
	g_clear_object (&self->encoder);
	g_clear_object (&self->sound);
	if (!good)
		return FALSE;
	if (self->n_sound == 0)
	{
		(void)g_unlink (self->wave);
		if (g_rename (self->silent, self->path) == 0)
			return TRUE;
		g_set_error (error, G_IO_ERROR, G_IO_ERROR_FAILED, "cannot write %s", self->path);
		return FALSE;
	}
	/* Ears have room for 100 dB between wind and a rifle, a living room has not: what is
	 * quiet comes up, and after a burst it takes a second to.  The limiter only touches
	 * what would be cut off, and looks between the samples too. */
	filter = g_strconcat ("compand=attacks=0.015:decays=0.8:points=-100/-60|-65/-42|-40/-29|-20/-17|-8/-7|0/-1:soft-knee=6:volume=-60:delay=0.012,"
	                      "aresample=192000,alimiter=limit=0.84:attack=1:release=60:level=false,aresample=48000",
	                      self->steady ? ",acompressor=threshold=-25dB:ratio=3.5:attack=12:release=500:knee=6:detection=rms:makeup=1,volume=4dB" : NULL, NULL);
	join = g_subprocess_new (G_SUBPROCESS_FLAGS_NONE, error, "ffmpeg", "-loglevel", "error", "-y", "-i", self->silent,
	                         "-f", "f32le", "-ar", "48000", "-ac", "2", "-i", self->wave, "-c:v", "copy",
	                         "-af", filter, "-c:a", "aac", "-b:a", "256k", "-shortest",
	                         "-movflags", "+faststart", self->path, NULL);
	if (join == NULL || !g_subprocess_wait_check (join, NULL, error))
		return FALSE;
	(void)g_unlink (self->silent);
	(void)g_unlink (self->wave);
	g_print ("%s: %u pictures, %.1f s\n", self->path, self->n_pictures, (gdouble)self->n_pictures / self->rate);
	return TRUE;
}

gboolean
lcy_film_save_canvas(
	GrlRenderTexture *canvas,
	const gchar      *path
){
	g_autofree gchar *folder = NULL;
	Image             image;
	gboolean          written;

	folder = g_path_get_dirname (path);
	(void)g_mkdir_with_parents (folder, 0755);
	image = read_canvas (canvas);
	ImageFlipVertical (&image);
	ImageFormat (&image, PIXELFORMAT_UNCOMPRESSED_R8G8B8);
	written = ExportImage (image, path);
	UnloadImage (image);
	return written;
}
