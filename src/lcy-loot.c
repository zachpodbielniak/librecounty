/* lcy-loot.c - things, what they are kept in, and who has found them
 *
 * Copyright 2027 Zach Podbielniak
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "lcy-loot.h"

#include <math.h>
#include <string.h>

typedef struct
{
	gchar    *item;
	guint     count;
	gboolean  taken;
} Lot;

typedef struct
{
	gchar  *title;
	gfloat  at[3];
	GArray *lots;
	gfloat  works;      /* seconds on the next one */
} Container;

struct _LcyLoot
{
	GObject     parent_instance;

	GArray     *containers;
	GHashTable *owned;      /* "who/item" to how many */
};

G_DEFINE_FINAL_TYPE (LcyLoot, lcy_loot, G_TYPE_OBJECT)

static void
lot_clear(
	gpointer data
){
	g_free (((Lot *)data)->item);
}

static void
container_clear(
	gpointer data
){
	g_free (((Container *)data)->title);
	g_array_unref (((Container *)data)->lots);
}

static void
lcy_loot_finalize(
	GObject *object
){
	g_array_unref (LCY_LOOT (object)->containers);
	g_hash_table_unref (LCY_LOOT (object)->owned);
	G_OBJECT_CLASS (lcy_loot_parent_class)->finalize (object);
}

static void
lcy_loot_class_init(
	LcyLootClass *klass
){
	G_OBJECT_CLASS (klass)->finalize = lcy_loot_finalize;
}

static void
lcy_loot_init(
	LcyLoot *self
){
	self->containers = g_array_new (FALSE, TRUE, sizeof (Container));
	g_array_set_clear_func (self->containers, container_clear);
	self->owned = g_hash_table_new_full (g_str_hash, g_str_equal, g_free, NULL);
}

LcyLoot *
lcy_loot_new(
	void
){
	return (LcyLoot *)g_object_new (LCY_TYPE_LOOT, NULL);
}

static Container *
nth(
	LcyLoot *self,
	guint    container
){
	return container < self->containers->len ? &g_array_index (self->containers, Container, container) : NULL;
}

guint
lcy_loot_add_container(
	LcyLoot      *self,
	const gchar  *title,
	const gfloat *at
){
	Container box;

	g_return_val_if_fail (LCY_IS_LOOT (self), 0);

	memset (&box, 0, sizeof box);
	box.title = g_strdup (title);
	memcpy (box.at, at, sizeof box.at);
	box.lots = g_array_new (FALSE, TRUE, sizeof (Lot));
	g_array_set_clear_func (box.lots, lot_clear);
	g_array_append_val (self->containers, box);
	return self->containers->len - 1u;
}

void
lcy_loot_put(
	LcyLoot     *self,
	guint        container,
	const gchar *item,
	guint        count
){
	Container *box;
	Lot        lot;

	g_return_if_fail (LCY_IS_LOOT (self));

	box = nth (self, container);
	g_return_if_fail (box != NULL && item != NULL && count > 0);
	lot.item = g_strdup (item);
	lot.count = count;
	lot.taken = FALSE;
	g_array_append_val (box->lots, lot);
}

gint
lcy_loot_find_near(
	LcyLoot      *self,
	const gfloat *at
){
	gfloat best = LCY_LOOT_REACH;
	gint   found = -1;
	guint  i;

	g_return_val_if_fail (LCY_IS_LOOT (self), -1);

	for (i = 0; i < self->containers->len; i++)
	{
		const Container *box = nth (self, i);
		const gfloat     far = hypotf (box->at[0] - at[0], box->at[2] - at[2]);

		if (far < best && fabsf (box->at[1] - at[1]) < 2.2f)
		{
			best = far;
			found = (gint)i;
		}
	}
	return found;
}

const gchar *
lcy_loot_search(
	LcyLoot     *self,
	const gchar *who,
	guint        container,
	gfloat       delta
){
	Container *box;
	guint      i;

	g_return_val_if_fail (LCY_IS_LOOT (self) && who != NULL, NULL);

	box = nth (self, container);
	for (i = 0; box != NULL && i < box->lots->len; i++)
	{
		Lot *lot = &g_array_index (box->lots, Lot, i);

		if (lot->taken)
			continue;
		box->works += delta;
		if (box->works < LCY_LOOT_TAKES)
			return NULL;
		box->works = 0.0f;
		lot->taken = TRUE;
		lcy_loot_give (self, who, lot->item, (gint)lot->count);
		return lot->item;
	}
	return NULL;
}

guint
lcy_loot_count(
	LcyLoot     *self,
	const gchar *who,
	const gchar *item
){
	g_autofree gchar *key = NULL;

	g_return_val_if_fail (LCY_IS_LOOT (self), 0);

	key = g_strconcat (who, "/", item, NULL);
	return GPOINTER_TO_UINT (g_hash_table_lookup (self->owned, key));
}

void
lcy_loot_give(
	LcyLoot     *self,
	const gchar *who,
	const gchar *item,
	gint         count
){
	gint now;

	g_return_if_fail (LCY_IS_LOOT (self));

	now = MAX ((gint)lcy_loot_count (self, who, item) + count, 0);
	g_hash_table_replace (self->owned, g_strconcat (who, "/", item, NULL), GUINT_TO_POINTER ((guint)now));
}

void
lcy_loot_take_along(
	LcyLoot *self,
	LcyLoot *from
){
	GHashTableIter iter;
	gpointer       key;
	gpointer       count;

	g_return_if_fail (LCY_IS_LOOT (self) && LCY_IS_LOOT (from));

	g_hash_table_iter_init (&iter, from->owned);
	while (g_hash_table_iter_next (&iter, &key, &count))
		g_hash_table_replace (self->owned, g_strdup ((const gchar *)key), count);
}

void
lcy_loot_give_list(
	LcyLoot     *self,
	const gchar *who,
	const gchar *list
){
	g_auto(GStrv) lots = NULL;
	guint         i;

	g_return_if_fail (LCY_IS_LOOT (self) && who != NULL && list != NULL);

	lots = g_strsplit (list, ",", -1);
	for (i = 0; lots[i] != NULL; i++)
	{
		gchar *count = strrchr (g_strstrip (lots[i]), ' ');

		if (count == NULL)
			continue;
		*count = '\0';
		lcy_loot_give (self, who, lots[i], (gint)g_ascii_strtoll (count + 1, NULL, 10));
	}
}

const gchar *
lcy_loot_get_title(
	LcyLoot *self,
	guint    container
){
	g_return_val_if_fail (LCY_IS_LOOT (self), NULL);

	return nth (self, container) != NULL ? nth (self, container)->title : NULL;
}

guint
lcy_loot_get_n_items(
	LcyLoot *self,
	guint    container
){
	g_return_val_if_fail (LCY_IS_LOOT (self), 0);

	return nth (self, container) != NULL ? nth (self, container)->lots->len : 0;
}

const gchar *
lcy_loot_get_item(
	LcyLoot  *self,
	guint     container,
	guint     index,
	guint    *count,
	gboolean *taken
){
	const Container *box;
	const Lot       *lot;

	g_return_val_if_fail (LCY_IS_LOOT (self), NULL);

	box = nth (self, container);
	if (box == NULL || index >= box->lots->len)
		return NULL;
	lot = &g_array_index (box->lots, Lot, index);
	if (count != NULL)
		*count = lot->count;
	if (taken != NULL)
		*taken = lot->taken;
	return lot->item;
}
