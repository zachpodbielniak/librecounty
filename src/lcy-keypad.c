/* lcy-keypad.c - a lock with keys
 *
 * Copyright 2027 Zach Podbielniak
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "lcy-keypad.h"

#include <string.h>

/* metres from one key to the next */
#define KEYS_APART (0.024f)

struct _LcyKeypad
{
	GObject  parent_instance;

	gchar    code[LCY_CODE_DIGITS + 1];
	gchar    typed[LCY_CODE_DIGITS + 1];
	guint    n;
	gboolean open;
};

G_DEFINE_FINAL_TYPE (LcyKeypad, lcy_keypad, G_TYPE_OBJECT)

static void
lcy_keypad_class_init(
	LcyKeypadClass *klass
){
	(void)klass;
}

static void
lcy_keypad_init(
	LcyKeypad *self
){
	(void)self;
}

LcyKeypad *
lcy_keypad_new(
	const gchar *code
){
	LcyKeypad *self;

	if (code == NULL || strlen (code) != LCY_CODE_DIGITS || strspn (code, "0123456789") != LCY_CODE_DIGITS)
		return NULL;
	self = (LcyKeypad *)g_object_new (LCY_TYPE_KEYPAD, NULL);
	memcpy (self->code, code, sizeof self->code);
	return self;
}

gchar *
lcy_keypad_draw_code(
	guint32      seed,
	const gchar *name
){
	g_autoptr(GRand) chance = NULL;
	gint             first;

	chance = g_rand_new_with_seed (seed ^ g_str_hash (name));
	/* 1000 to 9999: one that begins with 0 looks like a mistake on a note */
	first = g_rand_int_range (chance, 1000, 10000);
	return g_strdup_printf ("%d", first);
}

const gchar *
lcy_keypad_get_code(
	LcyKeypad *self
){
	g_return_val_if_fail (LCY_IS_KEYPAD (self), NULL);

	return self->code;
}

LcyKeypadAnswer
lcy_keypad_press(
	LcyKeypad *self,
	gchar      key
){
	g_return_val_if_fail (LCY_IS_KEYPAD (self), LCY_KEYPAD_NOTHING);

	if (self->open || (key != '*' && !g_ascii_isdigit (key)))
		return LCY_KEYPAD_NOTHING;
	if (key == '*')
	{
		self->n = 0;
		return LCY_KEYPAD_TAKEN;
	}
	self->typed[self->n++] = key;
	if (self->n < LCY_CODE_DIGITS)
		return LCY_KEYPAD_TAKEN;
	self->n = 0;
	self->open = memcmp (self->typed, self->code, LCY_CODE_DIGITS) == 0;
	return self->open ? LCY_KEYPAD_OPEN : LCY_KEYPAD_REFUSED;
}

guint
lcy_keypad_get_n_typed(
	LcyKeypad *self
){
	g_return_val_if_fail (LCY_IS_KEYPAD (self), 0);

	return self->n;
}

gboolean
lcy_keypad_is_open(
	LcyKeypad *self
){
	g_return_val_if_fail (LCY_IS_KEYPAD (self), FALSE);

	return self->open;
}

gboolean
lcy_keypad_find_key(
	gchar   key,
	gfloat *out_right,
	gfloat *out_up
){
	static const gchar keys[] = "123456789*0#";
	const gchar       *at;

	at = key != '\0' ? strchr (keys, key) : NULL;
	if (at == NULL)
		return FALSE;
	*out_right = ((gfloat)((at - keys) % 3) - 1.0f) * KEYS_APART;
	*out_up = 0.016f - (gfloat)((at - keys) / 3) * KEYS_APART;
	return TRUE;
}
