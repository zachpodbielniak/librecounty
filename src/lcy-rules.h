/* lcy-rules.h - who belongs together, and who may hurt whom
 *
 * Copyright 2027 Zach Podbielniak
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#pragma once

#include <glib-object.h>

G_BEGIN_DECLS

#define LCY_TYPE_RULES (lcy_rules_get_type ())

G_DECLARE_FINAL_TYPE (LcyRules, lcy_rules, LCY, RULES, GObject)

/**
 * LcyRelation:
 * @LCY_RELATION_NEUTRAL: they leave each other alone until one of them does not
 * @LCY_RELATION_FRIENDLY: they help each other
 * @LCY_RELATION_HOSTILE: they shoot on sight
 *
 * What one faction thinks of another.
 */
typedef enum
{
	LCY_RELATION_NEUTRAL,
	LCY_RELATION_FRIENDLY,
	LCY_RELATION_HOSTILE
} LcyRelation;

/**
 * LcySide:
 * @faction: (nullable): the faction somebody is in
 * @group: number of the party of people they go with, 0 for none
 * @player: whether a person plays them
 *
 * What the rules have to know of somebody.
 */
typedef struct
{
	const gchar *faction;
	guint        group;
	gboolean     player;
} LcySide;

/**
 * lcy_rules_new:
 *
 * Rules without any faction: nobody has anything against anybody, and players
 * cannot hurt each other.
 *
 * Returns: (transfer full): the rules
 */
LcyRules *
lcy_rules_new(
	void
);

/**
 * lcy_rules_set_pvp:
 * @self: the rules
 * @pvp: whether players can hurt players who are not in their group
 */
void
lcy_rules_set_pvp(
	LcyRules *self,
	gboolean  pvp
);

/**
 * lcy_rules_set_friendly_fire:
 * @self: the rules
 * @friendly_fire: whether a bullet hurts somebody of one's own group too
 */
void
lcy_rules_set_friendly_fire(
	LcyRules *self,
	gboolean  friendly_fire
);

/**
 * lcy_rules_add_faction:
 * @self: the rules
 * @name: its name
 *
 * Makes a faction known. One that is there already stays as it is.
 */
void
lcy_rules_add_faction(
	LcyRules    *self,
	const gchar *name
);

/**
 * lcy_rules_has_faction:
 * @self: the rules
 * @name: a name
 *
 * Returns: whether there is such a faction
 */
gboolean
lcy_rules_has_faction(
	LcyRules    *self,
	const gchar *name
);

/**
 * lcy_rules_set_relation:
 * @self: the rules
 * @a: a faction
 * @b: another one
 * @relation: what they think of each other, both ways
 *
 * Returns: %FALSE when one of them is not known, or both are the same
 */
gboolean
lcy_rules_set_relation(
	LcyRules    *self,
	const gchar *a,
	const gchar *b,
	LcyRelation  relation
);

/**
 * lcy_rules_get_relation:
 * @self: the rules
 * @a: (nullable): a faction
 * @b: (nullable): another one
 *
 * Returns: what they think of each other; those of one faction are friends
 */
LcyRelation
lcy_rules_get_relation(
	LcyRules    *self,
	const gchar *a,
	const gchar *b
);

/**
 * lcy_rules_may_hurt:
 * @self: the rules
 * @who: who shoots, bites or drives
 * @whom: who would be hurt
 *
 * The one place that answers this, for bullets, teeth and bumpers alike. Whoever
 * is in charge of a game asks it: this program now, a server later.
 *
 * Returns: whether it hurts
 */
gboolean
lcy_rules_may_hurt(
	LcyRules      *self,
	const LcySide *who,
	const LcySide *whom
);

/**
 * lcy_rules_dup_foes:
 * @self: the rules
 * @faction: a faction
 *
 * The factions that @faction shoots at on sight, as the engine's fighters want
 * to be told: names with commas between them, in the order of the alphabet.
 *
 * Returns: (transfer full): the names, empty when it has no enemies
 */
gchar *
lcy_rules_dup_foes(
	LcyRules    *self,
	const gchar *faction
);

G_END_DECLS
