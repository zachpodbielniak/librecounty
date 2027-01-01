/* lcy-hud.h - what is drawn over the picture
 *
 * Copyright 2027 Zach Podbielniak
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#pragma once

#include "lcy-session.h"

G_BEGIN_DECLS

#define LCY_TYPE_HUD (lcy_hud_get_type ())

G_DECLARE_FINAL_TYPE (LcyHud, lcy_hud, LCY, HUD, GObject)

/**
 * lcy_hud_new:
 * @data: the data folder
 * @height: of the picture, for the size of its letters
 * @error: return location
 *
 * Reads data/items/items.yaml and loads a font.  It reads files, and wants a window: for
 * before a game runs.
 *
 * Returns: (transfer full) (nullable): it
 */
LcyHud *
lcy_hud_new(
	const gchar  *data,
	gint          height,
	GError      **error
);

/**
 * lcy_hud_draw_subtitle:
 * @self: a #LcyHud
 * @who: (nullable): who says it
 * @text: what is said
 * @width: of the picture
 * @height: of the picture
 */
void
lcy_hud_draw_subtitle(
	LcyHud      *self,
	const gchar *who,
	const gchar *text,
	gint         width,
	gint         height
);

/**
 * lcy_hud_draw_hint:
 * @self: a #LcyHud
 * @text: what the keys do here
 * @width: of the picture
 * @height: of the picture
 */
void
lcy_hud_draw_hint(
	LcyHud      *self,
	const gchar *text,
	gint         width,
	gint         height
);

/**
 * lcy_hud_draw_loot:
 * @self: a #LcyHud
 * @loot: what there is
 * @container: the one that is open
 * @width: of the picture
 * @height: of the picture
 *
 * The open container beside whoever searches it: a card for each thing, dark when it is
 * taken.
 */
void
lcy_hud_draw_loot(
	LcyHud  *self,
	LcyLoot *loot,
	guint    container,
	gint     width,
	gint     height
);

/**
 * lcy_hud_draw_card:
 * @self: a #LcyHud
 * @title: in large letters
 * @below: (nullable): in small ones
 * @shows: 0 to 1, how much of it is there
 * @width: of the picture
 * @height: of the picture
 *
 * A title on a dark picture.
 */
void
lcy_hud_draw_card(
	LcyHud      *self,
	const gchar *title,
	const gchar *below,
	gfloat       shows,
	gint         width,
	gint         height
);

/**
 * lcy_hud_draw_binoculars:
 * @self: a #LcyHud
 * @width: of the picture
 * @height: of the picture
 *
 * Everything but two circles is dark.
 */
void
lcy_hud_draw_binoculars(
	LcyHud *self,
	gint    width,
	gint    height
);

/**
 * lcy_hud_draw_hurt:
 * @self: a #LcyHud
 * @health: 0 to 100
 * @dull: 0 to 1, how much hearing is gone
 * @width: of the picture
 * @height: of the picture
 *
 * The rim of the picture closes in.
 */
void
lcy_hud_draw_hurt(
	LcyHud *self,
	gfloat  health,
	gfloat  dull,
	gint    width,
	gint    height
);

G_END_DECLS
