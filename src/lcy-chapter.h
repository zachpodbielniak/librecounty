/* lcy-chapter.h - a place with what happens there, as data
 *
 * Copyright 2027 Zach Podbielniak
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#pragma once

#include "lcy-stage.h"

G_BEGIN_DECLS

#define LCY_TYPE_CHAPTER (lcy_chapter_get_type ())

G_DECLARE_FINAL_TYPE (LcyChapter, lcy_chapter, LCY, CHAPTER, GObject)

/**
 * lcy_chapter_new_from_data:
 * @text: YAML
 * @name: what messages call it
 * @error: return location
 *
 * Reads a chapter, see docs/systems/chapters.org.
 *
 * Returns: (transfer full) (nullable): the chapter
 */
LcyChapter *
lcy_chapter_new_from_data(
	const gchar  *text,
	const gchar  *name,
	GError      **error
);

/**
 * lcy_chapter_new_from_file:
 * @path: a *.chapter.yaml
 * @error: return location
 *
 * Reads a chapter.  This waits for the disk: for before a game runs.
 *
 * Returns: (transfer full) (nullable): the chapter
 */
LcyChapter *
lcy_chapter_new_from_file(
	const gchar  *path,
	GError      **error
);

/**
 * lcy_chapter_get_level:
 * @self: a chapter
 *
 * Returns: (transfer none): its level, below the data folder
 */
const gchar *
lcy_chapter_get_level(
	LcyChapter *self
);

/**
 * lcy_chapter_get_length:
 * @self: a chapter
 *
 * Returns: how long its film is, in seconds
 */
gdouble
lcy_chapter_get_length(
	LcyChapter *self
);

/**
 * lcy_chapter_get_ears:
 * @self: a chapter
 *
 * Returns: (transfer none) (nullable): whose ears everything is heard with; %NULL for
 *   those of the camera
 */
const gchar *
lcy_chapter_get_ears(
	LcyChapter *self
);

/**
 * lcy_chapter_is_steady:
 * @self: a chapter
 *
 * Returns: whether its film is levelled as a drive is: nothing in it has to be as loud as
 *   a shot
 */
gboolean
lcy_chapter_is_steady(
	LcyChapter *self
);

/**
 * lcy_chapter_take_over:
 * @self: a chapter
 * @who: (nullable): who is played by a person from now on
 * @car: (nullable): their car
 *
 * Cues do not tell @who what to do any more, nor drive @car.  Only what puts them into
 * it at the beginning is left.
 */
void
lcy_chapter_take_over(
	LcyChapter  *self,
	const gchar *who,
	const gchar *car
);

/**
 * lcy_chapter_get_gate:
 * @self: a chapter
 * @stage: its level, with its people
 * @time: seconds of the chapter
 *
 * A gate is a moment at which the clock of a chapter waits for whoever plays, until they
 * have done something.  A film has no gates.
 *
 * Returns: (transfer none) (nullable): what they have to do, %NULL when the clock may go on
 */
const gchar *
lcy_chapter_get_gate(
	LcyChapter *self,
	LcyStage   *stage,
	gdouble     time
);

/**
 * lcy_chapter_get_carried:
 * @self: a chapter
 *
 * Returns: (transfer none) (nullable): what who plays has when this chapter is begun by
 *   itself, as "muffs 1, note 1"
 */
const gchar *
lcy_chapter_get_carried(
	LcyChapter *self
);

/**
 * lcy_chapter_fill_tires:
 * @self: a chapter
 * @car: an entity with a vehicle
 * @kpa: the air its tires are to have
 * @rate: kPa a second
 *
 * Puts a compressor to work, as the cue air does.
 */
void
lcy_chapter_fill_tires(
	LcyChapter  *self,
	const gchar *car,
	gdouble      kpa,
	gdouble      rate
);

/**
 * lcy_chapter_populate:
 * @self: a chapter
 * @stage: its level
 * @rules: who may hurt whom
 * @seed: of chance, and of the codes of this game
 * @error: return location
 *
 * Gives the stage a session with the people the chapter names.  A chapter without any
 * leaves it as it is.
 *
 * Returns: %FALSE when somebody is not there
 */
gboolean
lcy_chapter_populate(
	LcyChapter  *self,
	LcyStage    *stage,
	LcyRules    *rules,
	guint32      seed,
	GError     **error
);

/**
 * lcy_chapter_play:
 * @self: a chapter
 * @stage: its level
 * @from: seconds of the chapter that have been played
 * @to: and that will have been
 * @error: return location
 *
 * Does what the cues between those two moments say, before a step.
 *
 * Returns: %FALSE when a cue is about something that is not there
 */
gboolean
lcy_chapter_play(
	LcyChapter  *self,
	LcyStage    *stage,
	gdouble      from,
	gdouble      to,
	GError     **error
);

/**
 * lcy_chapter_look:
 * @self: a chapter
 * @stage: its level
 * @time: seconds of the chapter
 * @delta: seconds since the last call
 * @view: (out caller-allocates): from where it is seen now
 *
 * The camera of that moment.  Call it once for each picture: cameras that follow
 * somebody lag behind them.
 */
void
lcy_chapter_look(
	LcyChapter *self,
	LcyStage   *stage,
	gdouble     time,
	gdouble     delta,
	LcyView    *view
);

/**
 * lcy_chapter_is_through_glasses:
 * @self: a chapter
 * @time: seconds of the chapter
 *
 * Returns: whether the camera looks through binoculars then
 */
gboolean
lcy_chapter_is_through_glasses(
	LcyChapter *self,
	gdouble     time
);

/**
 * lcy_chapter_get_card:
 * @self: a chapter
 * @time: seconds of the chapter
 * @below: (out) (transfer none) (nullable): what stands under the title
 * @shows: (out): 0 to 1, how much of it is there
 *
 * Returns: (transfer none) (nullable): a title that stands over the picture then
 */
const gchar *
lcy_chapter_get_card(
	LcyChapter   *self,
	gdouble       time,
	const gchar **below,
	gfloat       *shows
);

/**
 * lcy_chapter_get_darkness:
 * @self: a chapter
 * @time: seconds of the chapter
 *
 * Returns: 0 to 1, how dark the picture is: chapters come out of the dark and go there
 */
gfloat
lcy_chapter_get_darkness(
	LcyChapter *self,
	gdouble     time
);

/**
 * lcy_chapter_load_voices:
 * @self: a chapter
 *
 * Reads the recordings of all its lines; lcy_chapter_populate() does it too.  Blocks: for
 * while a level loads.
 */
void
lcy_chapter_load_voices(
	LcyChapter *self
);

/**
 * lcy_chapter_check_voices:
 * @self: a chapter that has been populated
 * @error: (nullable): return location for what is wrong
 *
 * Whether everything that is said in it has been spoken by tools/make-voices.py, and nobody
 * talks while somebody else does.
 *
 * Returns: %FALSE with @error set when that is not so
 */
gboolean
lcy_chapter_check_voices(
	LcyChapter  *self,
	GError     **error
);

/**
 * lcy_chapter_get_subtitle:
 * @self: a chapter
 * @time: seconds of the chapter
 * @speaker: (out) (transfer none) (nullable): who says it
 *
 * Returns: (transfer none) (nullable): what is said then
 */
const gchar *
lcy_chapter_get_subtitle(
	LcyChapter   *self,
	gdouble       time,
	const gchar **speaker
);

G_END_DECLS
