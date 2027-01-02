/* lcy-voice.c - something that somebody says
 *
 * Copyright 2027 Zach Podbielniak
 * SPDX-License-Identifier: AGPL-3.0-or-later
 *
 * The lines themselves are spoken beforehand, by tools/make-voices.py.  Here they only come
 * out of a mouth, or out of a radio: that lets through 350 to 2900 Hz, is overdriven, and
 * begins and ends with the noise of a receiver without a sender.
 */

#include "lcy-voice.h"

#include <math.h>
#include <raylib.h>
#include <string.h>

/* seconds of hiss before and after what comes by radio */
#define SQUELCH (0.10)

struct _LcyVoice
{
	GObject  parent_instance;

	gfloat  *samples;
	guint    n_samples;
	guint    rate;
	gboolean radio;

	gdouble  at;            /* samples */
	guint32  dice;
	gdouble  low[3];
	gdouble  high[2];
};

static void lcy_voice_source_init (LrgAudioSourceInterface *iface);

G_DEFINE_FINAL_TYPE_WITH_CODE (LcyVoice, lcy_voice, G_TYPE_OBJECT, G_IMPLEMENT_INTERFACE (LRG_TYPE_AUDIO_SOURCE, lcy_voice_source_init))

static gdouble
draw(
	LcyVoice *self
){
	self->dice = self->dice * 1664525u + 1013904223u;
	return (gdouble)(self->dice >> 8) / 8388608.0 - 1.0;
}

/* What a small receiver makes of it. */
static gdouble
by_radio(
	LcyVoice *self,
	gdouble   x,
	gdouble   rate
){
	const gdouble top = 1.0 - exp (-2.0 * G_PI * 2900.0 / rate);
	const gdouble bottom = 1.0 - exp (-2.0 * G_PI * 350.0 / rate);

	x = tanh (4.0 * x + 0.035 * draw (self)) * 0.5;
	self->low[0] += (x - self->low[0]) * top;
	self->low[1] += (self->low[0] - self->low[1]) * top;
	self->high[0] += (self->low[1] - self->high[0]) * bottom;
	x = self->low[1] - self->high[0];
	self->high[1] += (x - self->high[1]) * bottom;
	return x - self->high[1];
}

static gboolean
lcy_voice_render(
	LrgAudioSource *source,
	gfloat         *out,
	guint           frames,
	guint           channels,
	guint           sample_rate
){
	LcyVoice     *self = LCY_VOICE (source);
	const gdouble step = (gdouble)self->rate / (gdouble)sample_rate;
	const gdouble hiss = self->radio ? SQUELCH * (gdouble)self->rate : 0.0;
	const gdouble end = (gdouble)self->n_samples + 2.0 * hiss;
	guint         i;
	guint         c;

	for (i = 0; i < frames && self->at < end; i++)
	{
		const gdouble place = self->at - hiss;
		gdouble       x = 0.0;

		if (place >= 0.0 && place < (gdouble)self->n_samples - 1.0)
		{
			const guint   n = (guint)place;
			const gdouble part = place - (gdouble)n;

			x = self->samples[n] * (1.0 - part) + self->samples[n + 1u] * part;
		}
		else if (self->radio)
			x = 0.045 * draw (self);
		if (self->radio)
			x = by_radio (self, x, (gdouble)sample_rate);
		for (c = 0; c < channels; c++)
			out[i * channels + c] += (gfloat)CLAMP (x, -1.0, 1.0);
		self->at += step;
	}
	return self->at < end;
}

static void
lcy_voice_reset(
	LrgAudioSource *source
){
	LcyVoice *self = LCY_VOICE (source);

	self->at = 0.0;
	self->dice = 7u;
	memset (self->low, 0, sizeof self->low);
	memset (self->high, 0, sizeof self->high);
}

static void
lcy_voice_source_init(
	LrgAudioSourceInterface *iface
){
	iface->render = lcy_voice_render;
	iface->reset = lcy_voice_reset;
}

static void
lcy_voice_finalize(
	GObject *object
){
	g_free (LCY_VOICE (object)->samples);
	G_OBJECT_CLASS (lcy_voice_parent_class)->finalize (object);
}

static void
lcy_voice_class_init(
	LcyVoiceClass *klass
){
	G_OBJECT_CLASS (klass)->finalize = lcy_voice_finalize;
}

static void
lcy_voice_init(
	LcyVoice *self
){
	self->dice = 7u;
}

gchar *
lcy_voice_find_path(
	const gchar *data,
	const gchar *who,
	const gchar *says
){
	g_autoptr(GString) name = NULL;
	g_autofree gchar  *person = NULL;
	const gchar       *p;

	g_return_val_if_fail (data != NULL && who != NULL && says != NULL, NULL);

	/* small letters and digits, and one dash for all between them */
	name = g_string_new (NULL);
	for (p = says; *p != '\0'; p++)
	{
		if (g_ascii_isalnum (*p))
			g_string_append_c (name, g_ascii_tolower (*p));
		else if (name->len > 0 && name->str[name->len - 1u] != '-')
			g_string_append_c (name, '-');
	}
	if (name->len > 60u)
		g_string_truncate (name, 60u);
	while (name->len > 0 && name->str[name->len - 1u] == '-')
		g_string_truncate (name, name->len - 1u);
	g_string_append (name, ".ogg");
	person = g_ascii_strdown (who, -1);
	return g_build_filename (data, "voices", person, name->str, NULL);
}

LcyVoice *
lcy_voice_new_from_file(
	const gchar *path
){
	LcyVoice *self;
	Wave      wave;
	gfloat   *samples;

	g_return_val_if_fail (path != NULL, NULL);

	if (!g_file_test (path, G_FILE_TEST_IS_REGULAR))
		return NULL;
	wave = LoadWave (path);
	if (wave.data == NULL || wave.frameCount < 2u || wave.sampleRate == 0u)
	{
		UnloadWave (wave);
		return NULL;
	}
	WaveFormat (&wave, (gint)wave.sampleRate, 32, 1);
	samples = (gfloat *)wave.data;
	self = (LcyVoice *)g_object_new (LCY_TYPE_VOICE, NULL);
	self->n_samples = wave.frameCount;
	self->rate = wave.sampleRate;
	self->samples = g_new (gfloat, self->n_samples);
	memcpy (self->samples, samples, self->n_samples * sizeof *samples);
	UnloadWave (wave);
	return self;
}

gdouble
lcy_voice_get_length(
	LcyVoice *self
){
	g_return_val_if_fail (LCY_IS_VOICE (self), 0.0);

	return (gdouble)self->n_samples / (gdouble)self->rate + (self->radio ? 2.0 * SQUELCH : 0.0);
}

void
lcy_voice_set_radio(
	LcyVoice *self,
	gboolean  radio
){
	g_return_if_fail (LCY_IS_VOICE (self));

	self->radio = radio;
}

gfloat
lcy_voice_get_level(
	LcyMood mood
){
	/* recordings have 0.1 in the mean, so 20 dB less than this is how loud somebody is */
	switch (mood)
	{
	case LCY_MOOD_LOW:   return 94.0f;
	case LCY_MOOD_TENSE: return 101.0f;
	case LCY_MOOD_SHOUT: return 110.0f;
	case LCY_MOOD_CALM:
	default:             return 98.0f;
	}
}
