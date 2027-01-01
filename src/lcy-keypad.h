/* lcy-keypad.h - a lock with keys
 *
 * Copyright 2027 Zach Podbielniak
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#pragma once

#include <glib-object.h>

G_BEGIN_DECLS

#define LCY_TYPE_KEYPAD (lcy_keypad_get_type ())

G_DECLARE_FINAL_TYPE (LcyKeypad, lcy_keypad, LCY, KEYPAD, GObject)

/* How many digits a code has */
#define LCY_CODE_DIGITS (4)

/**
 * LcyKeypadAnswer:
 * @LCY_KEYPAD_NOTHING: that was no key, or the lock is open already
 * @LCY_KEYPAD_TAKEN: a digit was taken, or all were cleared
 * @LCY_KEYPAD_REFUSED: that was the last digit, and the code is wrong
 * @LCY_KEYPAD_OPEN: that was the last digit, and the code is right
 *
 * What a keypad makes of a key.
 */
typedef enum
{
	LCY_KEYPAD_NOTHING,
	LCY_KEYPAD_TAKEN,
	LCY_KEYPAD_REFUSED,
	LCY_KEYPAD_OPEN
} LcyKeypadAnswer;

/**
 * lcy_keypad_new:
 * @code: its four digits
 *
 * Returns: (transfer full) (nullable): a locked keypad, or %NULL when that is no code
 */
LcyKeypad *
lcy_keypad_new(
	const gchar *code
);

/**
 * lcy_keypad_draw_code:
 * @seed: of this game
 * @name: of the lock
 *
 * A code that is another one in every game, and the same in all runs of one.
 *
 * Returns: (transfer full): four digits
 */
gchar *
lcy_keypad_draw_code(
	guint32      seed,
	const gchar *name
);

/**
 * lcy_keypad_get_code:
 * @self: a keypad
 *
 * Returns: (transfer none): what opens it: for a note that somebody is to find
 */
const gchar *
lcy_keypad_get_code(
	LcyKeypad *self
);

/**
 * lcy_keypad_press:
 * @self: a keypad
 * @key: '0' to '9', or '*' to begin anew
 *
 * Returns: what comes of it
 */
LcyKeypadAnswer
lcy_keypad_press(
	LcyKeypad *self,
	gchar      key
);

/**
 * lcy_keypad_get_n_typed:
 * @self: a keypad
 *
 * Returns: how many digits it has of a code that is not complete
 */
guint
lcy_keypad_get_n_typed(
	LcyKeypad *self
);

/**
 * lcy_keypad_is_open:
 * @self: a keypad
 *
 * Returns: whether the right code was typed
 */
gboolean
lcy_keypad_is_open(
	LcyKeypad *self
);

/**
 * lcy_keypad_find_key:
 * @key: '0' to '9', '*' or '#'
 * @out_right: (out): metres to the right of the middle, for who stands before it
 * @out_up: (out): metres above the middle
 *
 * Where a key is on the keypads of tools/make-places.py.
 *
 * Returns: %FALSE when there is no such key
 */
gboolean
lcy_keypad_find_key(
	gchar   key,
	gfloat *out_right,
	gfloat *out_up
);

G_END_DECLS
