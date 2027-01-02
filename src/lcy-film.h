/* lcy-film.h - pictures and sound into one file
 *
 * Copyright 2027 Zach Podbielniak
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#pragma once

#include <graylib.h>
#include <gio/gio.h>

G_BEGIN_DECLS

#define LCY_TYPE_FILM (lcy_film_get_type ())

G_DECLARE_FINAL_TYPE (LcyFilm, lcy_film, LCY, FILM, GObject)

/* samples a second of each of two channels */
#define LCY_FILM_SOUND_RATE 48000u

/**
 * lcy_film_new:
 * @path: where it goes
 * @width: of a picture, even
 * @height: of a picture, even
 * @rate: pictures a second
 * @error: return location
 *
 * Begins a film; ffmpeg packs it.  There has to be a window.  Making a film is
 * batch work: its functions wait for files and for the encoder.
 *
 * Returns: (transfer full) (nullable): the film
 */
LcyFilm *
lcy_film_new(
	const gchar  *path,
	gint          width,
	gint          height,
	guint         rate,
	GError      **error
);

/**
 * lcy_film_set_steady:
 * @self: a film
 * @steady: whether an engine beside the camera is held down
 *
 * For films without shots: what is loud for longer stays well below one.  It counts when
 * the film is closed.
 */
void
lcy_film_set_steady(
	LcyFilm  *self,
	gboolean  steady
);

/**
 * lcy_film_get_canvas:
 * @self: a film
 *
 * Returns: (transfer none): what its pictures are drawn into
 */
GrlRenderTexture *
lcy_film_get_canvas(
	LcyFilm *self
);

/**
 * lcy_film_add_picture:
 * @self: a film
 * @error: return location
 *
 * Takes what is on the canvas as the next picture.
 *
 * Returns: %FALSE when the encoder has gone
 */
gboolean
lcy_film_add_picture(
	LcyFilm  *self,
	GError  **error
);

/**
 * lcy_film_add_sound:
 * @self: a film
 * @samples: (array): left and right by turns
 * @n_frames: pairs of them
 * @error: return location
 *
 * Puts sound after what there is.
 *
 * Returns: whether it could be kept
 */
gboolean
lcy_film_add_sound(
	LcyFilm       *self,
	const gfloat  *samples,
	guint          n_frames,
	GError       **error
);

/**
 * lcy_film_close:
 * @self: a film
 * @error: return location
 *
 * Ends the pictures and joins them with the sound.
 *
 * Returns: whether there is a film now
 */
gboolean
lcy_film_close(
	LcyFilm  *self,
	GError  **error
);

/**
 * lcy_film_save_canvas:
 * @canvas: what was drawn into
 * @path: a PNG
 *
 * Returns: whether it was written
 */
gboolean
lcy_film_save_canvas(
	GrlRenderTexture *canvas,
	const gchar      *path
);

G_END_DECLS
