/* lcy-play.h - the demo, played
 *
 * Copyright 2027 Zach Podbielniak
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#pragma once

#include "lcy-config.h"
#include "lcy-hud.h"
#include "lcy-player.h"

G_BEGIN_DECLS

/**
 * lcy_play_list_chapters:
 *
 * Returns: (transfer none) (array zero-terminated=1): the chapters of the demo, in their order
 */
const gchar *const *
lcy_play_list_chapters(
	void
);

/**
 * lcy_keys_let_go:
 * @keys: what was pressed
 *
 * Forgets what happens once: keys that went down, and how far the mouse moved.  What is held
 * stays held.  A window looks at its keys once a picture, and a slow machine makes several
 * steps for one: without this a door would open and close again.
 */
void
lcy_keys_let_go(
	LcyKeys *keys
);

/**
 * lcy_play_step:
 * @chapter: what happens
 * @stage: where
 * @player: who plays
 * @keys: what is pressed
 * @clock: (inout): seconds of the chapter
 * @error: return location
 *
 * One step of %LCY_STEP of a chapter that is played.  Its clock waits at its gates, and
 * the world does not.
 *
 * Returns: %FALSE when a cue is about something that is not there
 */
gboolean
lcy_play_step(
	LcyChapter     *chapter,
	LcyStage       *stage,
	LcyPlayer      *player,
	const LcyKeys  *keys,
	gdouble        *clock,
	GError        **error
);

/**
 * lcy_play_demo:
 * @window: what is played in
 * @config: how
 * @first: (nullable): the chapter to begin with, %NULL for the first
 * @seed: of this game: its codes, and everything else that is left to chance
 * @width: of the window
 * @height: of the window
 * @error: return location
 *
 * Plays one chapter after the other until the window is closed or the last one is over.
 * Who goes down begins the chapter again.
 *
 * Returns: %FALSE when something cannot be loaded
 */
gboolean
lcy_play_demo(
	GrlWindow    *window,
	LcyConfig    *config,
	const gchar  *first,
	guint32       seed,
	gint          width,
	gint          height,
	GError      **error
);

/**
 * lcy_play_set_quality:
 * @stage: what is drawn
 * @config: says how well
 *
 * The quality of the configuration, for pictures that have to be there in time.
 */
void
lcy_play_set_quality(
	LcyStage  *stage,
	LcyConfig *config
);

G_END_DECLS
