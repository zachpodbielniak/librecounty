/* lcy-voice.h - something that somebody says
 *
 * Copyright 2027 Zach Podbielniak
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#pragma once

#include <libregnum.h>

G_BEGIN_DECLS

#define LCY_TYPE_VOICE (lcy_voice_get_type ())

G_DECLARE_FINAL_TYPE (LcyVoice, lcy_voice, LCY, VOICE, GObject)

/**
 * LcyMood:
 * @LCY_MOOD_LOW: under their breath
 * @LCY_MOOD_CALM: as people talk
 * @LCY_MOOD_TENSE: louder than they want to
 * @LCY_MOOD_SHOUT: over gunfire
 *
 * How something is said, and so how loud it is.
 */
typedef enum
{
	LCY_MOOD_LOW,
	LCY_MOOD_CALM,
	LCY_MOOD_TENSE,
	LCY_MOOD_SHOUT
} LcyMood;

/**
 * lcy_voice_find_path:
 * @data: the data folder
 * @who: who says it
 * @says: what
 *
 * Returns: (transfer full): where the recording of a line is, if there is one:
 *   voices/WHO/WORDS.ogg, as tools/make-voices.py writes them
 */
gchar *
lcy_voice_find_path(
	const gchar *data,
	const gchar *who,
	const gchar *says
);

/**
 * lcy_voice_new_from_file:
 * @path: an .ogg or .wav file
 *
 * Reads it at once: for while a level loads.
 *
 * Returns: (transfer full) (nullable): an #LrgAudioSource, or %NULL when it cannot be read
 */
LcyVoice *
lcy_voice_new_from_file(
	const gchar *path
);

/**
 * lcy_voice_get_length:
 * @self: a voice
 *
 * Returns: seconds
 */
gdouble
lcy_voice_get_length(
	LcyVoice *self
);

/**
 * lcy_voice_set_radio:
 * @self: a voice
 * @radio: whether it comes out of a small loudspeaker, by radio
 *
 * To be said before it plays.
 */
void
lcy_voice_set_radio(
	LcyVoice *self,
	gboolean  radio
);

/**
 * lcy_voice_get_level:
 * @mood: how it is said
 *
 * Returns: dB, 1 m away, that a sample of 1 stands for
 */
gfloat
lcy_voice_get_level(
	LcyMood mood
);

G_END_DECLS
