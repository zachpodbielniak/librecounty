/* lcy-loot.h - things, what they are kept in, and who has found them
 *
 * Copyright 2027 Zach Podbielniak
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#pragma once

#include <glib-object.h>

G_BEGIN_DECLS

#define LCY_TYPE_LOOT (lcy_loot_get_type ())

G_DECLARE_FINAL_TYPE (LcyLoot, lcy_loot, LCY, LOOT, GObject)

/* Seconds that going through a container takes for each thing in it */
#define LCY_LOOT_TAKES (1.1f)
/* Metres arms reach into one */
#define LCY_LOOT_REACH (1.9f)

/**
 * lcy_loot_new:
 *
 * Returns: (transfer full): a place without any containers, and nobody has anything
 */
LcyLoot *
lcy_loot_new(
	void
);

/**
 * lcy_loot_add_container:
 * @self: a place
 * @title: what it is called when it is open
 * @at: (array fixed-size=3): where it is
 *
 * Returns: its number
 */
guint
lcy_loot_add_container(
	LcyLoot      *self,
	const gchar  *title,
	const gfloat *at
);

/**
 * lcy_loot_put:
 * @self: a place
 * @container: number of a container
 * @item: what is put in
 * @count: how many
 */
void
lcy_loot_put(
	LcyLoot     *self,
	guint        container,
	const gchar *item,
	guint        count
);

/**
 * lcy_loot_find_near:
 * @self: a place
 * @at: (array fixed-size=3): where somebody is
 *
 * Returns: the nearest container within %LCY_LOOT_REACH, or -1
 */
gint
lcy_loot_find_near(
	LcyLoot      *self,
	const gfloat *at
);

/**
 * lcy_loot_search:
 * @self: a place
 * @who: who searches
 * @container: number of a container
 * @delta: seconds of this step
 *
 * Goes on going through a container; one thing after the other changes hands.
 *
 * Returns: (transfer none) (nullable): what was found in this very step
 */
const gchar *
lcy_loot_search(
	LcyLoot     *self,
	const gchar *who,
	guint        container,
	gfloat       delta
);

/**
 * lcy_loot_count:
 * @self: a place
 * @who: somebody
 * @item: a thing
 *
 * Returns: how many of it they have
 */
guint
lcy_loot_count(
	LcyLoot     *self,
	const gchar *who,
	const gchar *item
);

/**
 * lcy_loot_give:
 * @self: a place
 * @who: somebody
 * @item: a thing
 * @count: how many; negative takes them away
 */
void
lcy_loot_give(
	LcyLoot     *self,
	const gchar *who,
	const gchar *item,
	gint         count
);

/**
 * lcy_loot_take_along:
 * @self: a place
 * @from: the one they come from
 *
 * Everybody has here what they had there.
 */
void
lcy_loot_take_along(
	LcyLoot *self,
	LcyLoot *from
);

/**
 * lcy_loot_give_list:
 * @self: a place
 * @who: somebody
 * @list: things, each with how many: "muffs 1, batteries 8"
 */
void
lcy_loot_give_list(
	LcyLoot     *self,
	const gchar *who,
	const gchar *list
);

/**
 * lcy_loot_get_title:
 * @self: a place
 * @container: number of a container
 *
 * Returns: (transfer none): what it is called
 */
const gchar *
lcy_loot_get_title(
	LcyLoot *self,
	guint    container
);

/**
 * lcy_loot_get_n_items:
 * @self: a place
 * @container: number of a container
 *
 * Returns: how many kinds of things are, or were, in it
 */
guint
lcy_loot_get_n_items(
	LcyLoot *self,
	guint    container
);

/**
 * lcy_loot_get_item:
 * @self: a place
 * @container: number of a container
 * @nth: 0 to lcy_loot_get_n_items() - 1
 * @count: (out) (optional): how many of it
 * @taken: (out) (optional): whether somebody has them already
 *
 * Returns: (transfer none) (nullable): what it is
 */
const gchar *
lcy_loot_get_item(
	LcyLoot  *self,
	guint     container,
	guint     nth,
	guint    *count,
	gboolean *taken
);

G_END_DECLS
