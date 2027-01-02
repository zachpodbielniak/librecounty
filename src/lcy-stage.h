/* lcy-stage.h - a level with what draws it and what is heard of it
 *
 * Copyright 2027 Zach Podbielniak
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#pragma once

#include <graylib.h>

#include "lcy-noise.h"
#include "lcy-voice.h"
#include "lcy-session.h"

G_BEGIN_DECLS

#define LCY_TYPE_STAGE (lcy_stage_get_type ())

G_DECLARE_FINAL_TYPE (LcyStage, lcy_stage, LCY, STAGE, GObject)

/* The fixed step of everything that decides something, in seconds */
#define LCY_STEP (1.0f / 60.0f)

/**
 * LcyView:
 * @eye: where the camera is
 * @target: what it looks at
 * @fov: vertical field of view in degrees
 * @cut: whether this is another view, not the one before a little further on
 *
 * From where a picture is taken.
 */
typedef struct
{
	gfloat   eye[3];
	gfloat   target[3];
	gfloat   fov;
	gboolean cut;
} LcyView;

/**
 * lcy_data_folder:
 *
 * The folder with the levels of the game: $LIBRECOUNTY_DATA, data/ beside the
 * program's checkout, or where it was installed.
 *
 * Returns: (transfer full) (nullable): it, or %NULL when there is none
 */
gchar *
lcy_data_folder(
	void
);

/**
 * lcy_stage_new:
 * @level: a level, by its path below the data folder
 * @draws: whether pictures are wanted; without, no model is loaded
 * @error: return location
 *
 * Loads a level. This reads files and builds meshes: it takes seconds, or
 * minutes the first time, and belongs before a game runs.
 *
 * Returns: (transfer full) (nullable): the stage
 */
LcyStage *
lcy_stage_new(
	const gchar  *level,
	gboolean      draws,
	GError      **error
);

/**
 * lcy_stage_get_world:
 * @self: a stage
 *
 * Returns: (transfer none): its world
 */
LrgWorld3D *
lcy_stage_get_world(
	LcyStage *self
);

/**
 * lcy_stage_get_renderer:
 * @self: a stage
 *
 * Returns: (transfer none) (nullable): what draws it; %NULL when nothing does
 */
LrgWorld3DRenderer *
lcy_stage_get_renderer(
	LcyStage *self
);

/**
 * lcy_stage_set_session:
 * @self: a stage
 * @session: (nullable): the people in it, who step with it
 */
void
lcy_stage_set_session(
	LcyStage   *self,
	LcySession *session
);

/**
 * lcy_stage_get_session:
 * @self: a stage
 *
 * Returns: (transfer none) (nullable): the people in it
 */
LcySession *
lcy_stage_get_session(
	LcyStage *self
);

/**
 * lcy_stage_step:
 * @self: a stage
 *
 * One step of %LCY_STEP: people decide and move, and then the level goes on.
 */
void
lcy_stage_step(
	LcyStage *self
);

/**
 * lcy_stage_listen:
 * @self: a stage
 * @at: (array fixed-size=3): where the ears are
 * @toward: (array fixed-size=3): what they face
 *
 * Puts the ears somewhere. They are those of the player, not of the camera:
 * who holds a rifle hears it from there.
 */
void
lcy_stage_listen(
	LcyStage     *self,
	const gfloat *at,
	const gfloat *toward
);

/**
 * lcy_stage_play:
 * @self: a stage
 * @name: what it is called, to stop it again
 * @kind: what makes the sound
 * @at: (array fixed-size=3): where it comes from
 *
 * Something is heard from now on, through the rooms and doors of the level.  What plays
 * under that name already stops.
 */
void
lcy_stage_play(
	LcyStage     *self,
	const gchar  *name,
	LcyNoiseKind  kind,
	const gfloat *at
);

/**
 * lcy_stage_say:
 * @self: a stage
 * @who: an entity of the level; somebody else is heard all the same
 * @says: what they say, for how the mouth moves
 * @voice: (nullable): the sound of it; without one only the mouth moves
 * @mood: how they say it
 * @radio: whether it comes out of a radio beside whoever listens
 * @seconds: how long the mouth moves
 *
 * Somebody talks.  What they said before ends.
 */
void
lcy_stage_say(
	LcyStage    *self,
	const gchar *who,
	const gchar *says,
	LcyVoice    *voice,
	LcyMood      mood,
	gboolean     radio,
	gdouble      seconds
);

/**
 * lcy_stage_stop:
 * @self: a stage
 * @name: as lcy_stage_play() had it
 */
void
lcy_stage_stop(
	LcyStage    *self,
	const gchar *name
);

/**
 * lcy_stage_set_ears:
 * @self: a stage
 * @hearing: how much loud noise harms them: 0 not at all, 1 as in life
 * @ringing: how loud they ring then: 0 not at all, 1 as the level has it
 * @muffs: whether muffs are worn
 *
 * Those of whoever plays, when the `air-sound3d` of the level has a microphone called ear.
 */
void
lcy_stage_set_ears(
	LcyStage *self,
	gfloat    hearing,
	gfloat    ringing,
	gboolean  muffs
);

/**
 * lcy_stage_get_hearing_loss:
 * @self: a stage
 *
 * Returns: how much of it is gone for now, 0 to 1
 */
gfloat
lcy_stage_get_hearing_loss(
	LcyStage *self
);

/**
 * lcy_stage_draw:
 * @self: a stage
 * @view: from where
 * @on: (nullable): what is drawn into, %NULL for the window
 * @width: of the window, when there is no @on
 * @height: of the window, when there is no @on
 *
 * Draws the level. Call it between the begin and the end of a frame.
 */
void
lcy_stage_draw(
	LcyStage         *self,
	const LcyView    *view,
	GrlRenderTexture *on,
	gint              width,
	gint              height
);

/**
 * lcy_stage_light_all:
 * @self: a stage
 * @below: name of an entity
 * @prefix: what names of lamps begin with
 * @on: whether they shine
 *
 * Switches the lamps below an entity by hand, such as those on a roof rack.
 *
 * Returns: how many there are
 */
guint
lcy_stage_light_all(
	LcyStage    *self,
	const gchar *below,
	const gchar *prefix,
	gboolean     on
);

G_END_DECLS
