/* lcy-rules.c - who belongs together, and who may hurt whom
 *
 * Copyright 2027 Zach Podbielniak
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "lcy-rules.h"

struct _LcyRules
{
	GObject     parent_instance;

	GHashTable *factions;       /* names, as a set */
	GHashTable *relations;      /* "a\nb" with a before b, to LcyRelation */
	gboolean    pvp;
	gboolean    friendly_fire;
};

G_DEFINE_FINAL_TYPE (LcyRules, lcy_rules, G_TYPE_OBJECT)

static void
lcy_rules_finalize(
	GObject *object
){
	LcyRules *self;

	self = LCY_RULES (object);
	g_hash_table_unref (self->factions);
	g_hash_table_unref (self->relations);
	G_OBJECT_CLASS (lcy_rules_parent_class)->finalize (object);
}

static void
lcy_rules_class_init(
	LcyRulesClass *klass
){
	G_OBJECT_CLASS (klass)->finalize = lcy_rules_finalize;
}

static void
lcy_rules_init(
	LcyRules *self
){
	self->factions = g_hash_table_new_full (g_str_hash, g_str_equal, g_free, NULL);
	self->relations = g_hash_table_new_full (g_str_hash, g_str_equal, g_free, NULL);
}

LcyRules *
lcy_rules_new(
	void
){
	return (LcyRules *)g_object_new (LCY_TYPE_RULES, NULL);
}

void
lcy_rules_set_pvp(
	LcyRules *self,
	gboolean  pvp
){
	g_return_if_fail (LCY_IS_RULES (self));
	self->pvp = pvp;
}

void
lcy_rules_set_friendly_fire(
	LcyRules *self,
	gboolean  friendly_fire
){
	g_return_if_fail (LCY_IS_RULES (self));
	self->friendly_fire = friendly_fire;
}

void
lcy_rules_add_faction(
	LcyRules    *self,
	const gchar *name
){
	g_return_if_fail (LCY_IS_RULES (self) && name != NULL);
	if (!g_hash_table_contains (self->factions, name))
		(void)g_hash_table_add (self->factions, g_strdup (name));
}

gboolean
lcy_rules_has_faction(
	LcyRules    *self,
	const gchar *name
){
	g_return_val_if_fail (LCY_IS_RULES (self), FALSE);
	return name != NULL && g_hash_table_contains (self->factions, name);
}

/* One key for both ways round: what two think of each other is one thing. */
static gchar *
make_key(
	const gchar *a,
	const gchar *b
){
	return g_strcmp0 (a, b) < 0 ? g_strconcat (a, "\n", b, NULL) : g_strconcat (b, "\n", a, NULL);
}

gboolean
lcy_rules_set_relation(
	LcyRules    *self,
	const gchar *a,
	const gchar *b,
	LcyRelation  relation
){
	g_return_val_if_fail (LCY_IS_RULES (self), FALSE);
	if (!lcy_rules_has_faction (self, a) || !lcy_rules_has_faction (self, b) || g_str_equal (a, b))
		return FALSE;
	g_hash_table_insert (self->relations, make_key (a, b), GINT_TO_POINTER (relation));
	return TRUE;
}

LcyRelation
lcy_rules_get_relation(
	LcyRules    *self,
	const gchar *a,
	const gchar *b
){
	g_autofree gchar *key = NULL;

	g_return_val_if_fail (LCY_IS_RULES (self), LCY_RELATION_NEUTRAL);
	if (a == NULL || b == NULL)
		return LCY_RELATION_NEUTRAL;
	if (g_str_equal (a, b))
		return LCY_RELATION_FRIENDLY;
	key = make_key (a, b);
	return (LcyRelation)GPOINTER_TO_INT (g_hash_table_lookup (self->relations, key));
}

gboolean
lcy_rules_may_hurt(
	LcyRules      *self,
	const LcySide *who,
	const LcySide *whom
){
	g_return_val_if_fail (LCY_IS_RULES (self) && who != NULL && whom != NULL, FALSE);
	/* those who go together, whatever factions they come from */
	if (who->group != 0 && who->group == whom->group)
		return self->friendly_fire;
	/* between people who play, the switch decides and nothing else */
	if (who->player && whom->player)
		return self->pvp;
	if (lcy_rules_get_relation (self, who->faction, whom->faction) == LCY_RELATION_FRIENDLY)
		return self->friendly_fire;
	return TRUE;
}

static gint
compare_names(
	gconstpointer a,
	gconstpointer b
){
	return g_strcmp0 (*(const gchar *const *)a, *(const gchar *const *)b);
}

gchar *
lcy_rules_dup_foes(
	LcyRules    *self,
	const gchar *faction
){
	g_autoptr(GPtrArray) foes = NULL;
	GHashTableIter       iter;
	gpointer             name;

	g_return_val_if_fail (LCY_IS_RULES (self), NULL);
	foes = g_ptr_array_new ();
	g_hash_table_iter_init (&iter, self->factions);
	while (g_hash_table_iter_next (&iter, &name, NULL))
		if (lcy_rules_get_relation (self, faction, (const gchar *)name) == LCY_RELATION_HOSTILE)
			g_ptr_array_add (foes, name);
	g_ptr_array_sort (foes, compare_names);
	g_ptr_array_add (foes, NULL);
	return g_strjoinv (", ", (gchar **)foes->pdata);
}
