/* lcy-noise.c - sounds that are worked out, not recorded
 *
 * Copyright 2027 Zach Podbielniak
 * SPDX-License-Identifier: AGPL-3.0-or-later
 *
 * A snarl is a voice: pulses of the folds in the throat, rough because every other one
 * comes early, with breath between them, through three resonances of a mouth that opens
 * and shuts.  Wind is noise through a band that moves with the gusts.  The siren is that
 * of a house: two tones near 3 kHz, where ears are best and piezo discs are loudest.
 */

#include "lcy-noise.h"

#include <math.h>
#include <string.h>

#define TURN (2.0 * G_PI)
/* seconds that a door swings before it is shut */
#define SLAMS (0.50)

/* A resonance, as a filter of second order */
typedef struct
{
	gdouble a;
	gdouble b;
	gdouble c;
	gdouble y1;
	gdouble y2;
} Formant;

struct _LcyNoise
{
	GObject      parent_instance;

	LcyNoiseKind kind;
	guint32      seed;
	guint32      dice;
	gint         force;        /* thousandths */

	gdouble      time;
	gdouble      phase;
	gdouble      second;
	gdouble      low[4];
	gdouble      pulse;
	gboolean     odd;
	gdouble      breath;       /* seconds of this snarl that are over */
	gdouble      lasts;
	gdouble      rests;
	gdouble      pitch;
	gdouble      gust;
	gdouble      gust_to;
	gdouble      chirps;
	Formant      mouth[3];
};

static void lcy_noise_source_init (LrgAudioSourceInterface *iface);

G_DEFINE_FINAL_TYPE_WITH_CODE (LcyNoise, lcy_noise, G_TYPE_OBJECT, G_IMPLEMENT_INTERFACE (LRG_TYPE_AUDIO_SOURCE, lcy_noise_source_init))

/* -1 to 1, the same for the same seed */
static gdouble
draw(
	LcyNoise *self
){
	self->dice = self->dice * 1664525u + 1013904223u;
	return (gdouble)(gint32)self->dice / 2147483648.0;
}

static void
tune(
	Formant *self,
	gdouble  hertz,
	gdouble  wide,
	gdouble  rate
){
	self->c = -exp (-TURN * wide / rate);
	self->b = 2.0 * exp (-G_PI * wide / rate) * cos (TURN * hertz / rate);
	self->a = 1.0 - self->b - self->c;
}

static gdouble
resound(
	Formant *self,
	gdouble  x
){
	const gdouble y = self->a * x + self->b * self->y1 + self->c * self->y2;

	self->y2 = self->y1;
	self->y1 = y;
	return y;
}

static gdouble
make_snarl(
	LcyNoise *self,
	gdouble   rate,
	gdouble   force
){
	gdouble opens;
	gdouble voice;
	gdouble air;
	gdouble out;

	if (self->rests > 0.0)
	{
		self->rests -= 1.0 / rate;
		if (self->rests > 0.0)
			return 0.0;
		self->breath = 0.0;
		self->lasts = 0.5 + 0.9 * (0.5 + 0.5 * draw (self));
		self->pitch = 62.0 + 46.0 * (0.5 + 0.5 * draw (self)) + 70.0 * force;
	}
	self->breath += 1.0 / rate;
	if (self->breath >= self->lasts)
	{
		self->rests = (0.25 + 1.6 * (0.5 + 0.5 * draw (self))) * (1.5 - force);
		return 0.0;
	}
	/* up, and down again; the mouth does it as well */
	opens = sin (G_PI * self->breath / self->lasts);
	self->phase += self->pitch * (1.0 + 0.22 * opens + 0.05 * self->low[0]) * (self->odd ? 1.16 : 0.88) / rate;
	self->low[0] += (draw (self) - self->low[0]) * 30.0 / rate * 8.0;
	if (self->phase >= 1.0)
	{
		self->phase -= 1.0;
		self->odd = !self->odd;
		self->pulse = 1.0 + 0.4 * draw (self);
	}
	voice = self->pulse * (self->phase < 0.55 ? sin (G_PI * self->phase / 0.55) : 0.0) - 0.34;
	air = draw (self) * (0.25 + 0.5 * (1.0 - self->phase));
	if (((guint)(self->time * rate) & 63u) == 0)
	{
		tune (&self->mouth[0], 340.0 + 420.0 * opens, 120.0, rate);
		tune (&self->mouth[1], 1050.0 + 350.0 * opens + 160.0 * self->low[0], 170.0, rate);
		tune (&self->mouth[2], 2450.0, 320.0, rate);
	}
	out = voice + 0.55 * air;
	out = resound (&self->mouth[0], out) + 0.75 * resound (&self->mouth[1], out) + 0.5 * resound (&self->mouth[2], out);
	return tanh (1.9 * out) * pow (opens, 0.6) * (0.35 + 0.65 * force);
}

static gdouble
make_wind(
	LcyNoise *self,
	gdouble   rate,
	gdouble   force
){
	gdouble cut;
	gdouble chirp = 0.0;

	if (self->lasts <= 0.0)
	{
		self->lasts = 1.5 + 3.5 * (0.5 + 0.5 * draw (self));
		self->gust_to = 0.25 + 0.75 * (0.5 + 0.5 * draw (self));
	}
	self->lasts -= 1.0 / rate;
	self->gust += (self->gust_to - self->gust) * 0.5 / rate;
	cut = TURN * (180.0 + 620.0 * self->gust * force) / rate;
	self->low[0] += (draw (self) - self->low[0]) * cut;
	self->low[1] += (self->low[0] - self->low[1]) * cut;
	self->low[2] += (self->low[1] - self->low[2]) * 0.004;
	/* a cricket: three strokes, and a wait */
	self->chirps -= 1.0 / rate;
	if (self->chirps < -0.14)
		self->chirps = 0.5 + 0.9 * (0.5 + 0.5 * draw (self));
	if (self->chirps < 0.0)
	{
		self->phase += TURN * 4300.0 / rate;
		chirp = 0.045 * sin (self->phase) * MAX (sin (-self->chirps / 0.14 * 3.0 * TURN), 0.0);
	}
	return 3.2 * (self->low[1] - self->low[2]) * (0.3 + 0.7 * self->gust) * (0.4 + 0.6 * force) + chirp;
}

/* One sample; FALSE when it is over. */
static gboolean
make(
	LcyNoise *self,
	gdouble   rate,
	gdouble  *out
){
	const gdouble force = (gdouble)g_atomic_int_get (&self->force) / 1000.0;
	const gdouble t = self->time;
	gdouble       rim;

	self->time += 1.0 / rate;
	switch (self->kind)
	{
	case LCY_NOISE_WIND:
		*out = make_wind (self, rate, force);
		return TRUE;
	case LCY_NOISE_SNARL:
		*out = make_snarl (self, rate, force);
		return TRUE;
	case LCY_NOISE_SIREN:
		/* up and down six times a second, hard at its edges */
		self->phase += TURN * (fmod (t, 0.166) < 0.083 ? 2750.0 : 3350.0) / rate;
		*out = 0.8 * tanh (2.2 * sin (self->phase));
		return TRUE;
	case LCY_NOISE_BEEP:
		self->phase += TURN * 2050.0 / rate;
		rim = MIN (MIN (t, 0.09 - t) / 0.003, 1.0);
		*out = MAX (rim, 0.0) * tanh (1.5 * sin (self->phase));
		return t < 0.09;
	case LCY_NOISE_REFUSED:
		self->phase += TURN * 640.0 / rate;
		*out = fmod (t, 0.26) < 0.19 ? 0.9 * tanh (3.0 * sin (self->phase)) : 0.0;
		return t < 0.75;
	case LCY_NOISE_ACCEPTED:
		self->phase += TURN * (t < 0.12 ? 1660.0 : 2220.0) / rate;
		*out = MAX (MIN (MIN (t, 0.36 - t) / 0.004, 1.0), 0.0) * tanh (1.3 * sin (self->phase));
		return t < 0.36;
	case LCY_NOISE_SNAP:
		/* fibres tear one after the other, quicker and quicker, and then the rest at once */
		self->pulse *= 1.0 - 420.0 / rate;
		self->lasts -= 1.0 / rate;
		if (self->lasts <= 0.0 && t < 0.13)
		{
			self->lasts = (0.030 - 0.19 * t) * (0.6 + 0.5 * (draw (self) + 1.0));
			self->lasts = MAX (self->lasts, 0.0012);
			self->pulse = 0.25 + 4.5 * t + 0.25 * draw (self);
		}
		self->low[0] += (draw (self) - self->low[0]) * 0.55;
		self->low[1] += (self->low[0] - self->low[1]) * 0.05;
		*out = 1.5 * self->pulse * (self->low[0] - 0.6 * self->low[1]) + (t > 0.10 ? 1.9 * self->low[1] * exp (-22.0 * (t - 0.10)) : 0.0);
		return t < 0.40;
	case LCY_NOISE_LATCH:
		/* the handle, the lock a moment after it, and hinges that want grease */
		self->low[0] += (draw (self) - self->low[0]) * 0.45;
		self->low[1] += (self->low[0] - self->low[1]) * 0.08;
		self->second += TURN * (310.0 + 160.0 * t) / rate;
		*out = 0.55 * (self->low[0] - self->low[1]) * exp (-160.0 * t)
		       + (t > 0.085 ? 1.5 * (self->low[0] - 0.4 * self->low[1]) * exp (-75.0 * (t - 0.085)) + 0.5 * sin (TURN * 165.0 * t) * exp (-38.0 * (t - 0.085)) : 0.0)
		       + 0.045 * sin (self->second + 2.5 * sin (TURN * 31.0 * t)) * MAX (sin (G_PI * CLAMP ((t - 0.2) / 0.5, 0.0, 1.0)), 0.0);
		return t < 0.75;
	case LCY_NOISE_SLAM:
	{
		/* sheet metal and rubber, the air of the cabin behind it, and the lock */
		const gdouble since = t - SLAMS;

		self->low[0] += (draw (self) - self->low[0]) * 0.30;
		self->low[1] += (self->low[0] - self->low[1]) * 0.05;
		*out = since < 0.0 ? 0.0
		       : 0.95 * sin (TURN * (74.0 - 22.0 * MIN (since * 6.0, 1.0)) * since) * exp (-15.0 * since)
		         + 2.6 * self->low[1] * exp (-22.0 * since) + 0.8 * (self->low[0] - self->low[1]) * exp (-95.0 * since)
		         + (since > 0.021 ? 0.45 * (self->low[0] - self->low[1]) * exp (-120.0 * (since - 0.021)) : 0.0);
		return since < 0.45;
	}
	case LCY_NOISE_COMPRESSOR:
	default:
		/* a stroke forty times a second, the motor over it, and the rattle of its feet */
		self->phase += 41.0 / rate;
		if (self->phase >= 1.0)
		{
			self->phase -= 1.0;
			self->pulse = 1.0 + 0.25 * draw (self);
		}
		self->second += TURN * 328.0 / rate;
		self->low[0] += (draw (self) - self->low[0]) * 0.35;
		*out = MIN (t / 0.4, 1.0) * (0.85 * self->pulse * exp (-16.0 * self->phase) * sin (TURN * 3.1 * self->phase) + 0.16 * sin (self->second)
		                             + 0.55 * self->low[0] * exp (-9.0 * self->phase));
		return TRUE;
	}
}

static gboolean
lcy_noise_render(
	LrgAudioSource *source,
	gfloat         *out,
	guint           frames,
	guint           channels,
	guint           sample_rate
){
	LcyNoise *self = LCY_NOISE (source);
	gboolean  goes_on = TRUE;
	guint     i;
	guint     c;

	for (i = 0; i < frames && goes_on; i++)
	{
		gdouble x = 0.0;

		goes_on = make (self, (gdouble)sample_rate, &x);
		for (c = 0; c < channels; c++)
			out[i * channels + c] += (gfloat)CLAMP (x, -1.0, 1.0);
	}
	return goes_on;
}

static void
lcy_noise_reset(
	LrgAudioSource *source
){
	LcyNoise *self = LCY_NOISE (source);

	self->dice = self->seed * 2654435761u + 1u;
	self->time = self->phase = self->second = self->pulse = self->breath = self->lasts = self->chirps = 0.0;
	self->gust = self->gust_to = 0.5;
	memset (self->low, 0, sizeof self->low);
	memset (self->mouth, 0, sizeof self->mouth);
	self->rests = 0.05 + 0.5 * (0.5 + 0.5 * draw (self));
	self->pitch = 90.0;
}

static void
lcy_noise_source_init(
	LrgAudioSourceInterface *iface
){
	iface->render = lcy_noise_render;
	iface->reset = lcy_noise_reset;
}

static void
lcy_noise_class_init(
	LcyNoiseClass *klass
){
	(void)klass;
}

static void
lcy_noise_init(
	LcyNoise *self
){
	self->force = 500;
}

LcyNoise *
lcy_noise_new(
	LcyNoiseKind kind,
	guint32      seed
){
	LcyNoise *self;

	self = (LcyNoise *)g_object_new (LCY_TYPE_NOISE, NULL);
	self->kind = kind;
	self->seed = seed;
	lcy_noise_reset (LRG_AUDIO_SOURCE (self));
	return self;
}

gfloat
lcy_noise_get_level(
	LcyNoiseKind kind
){
	switch (kind)
	{
	case LCY_NOISE_WIND:       return 86.0f;
	case LCY_NOISE_SNARL:      return 97.0f;
	case LCY_NOISE_SIREN:      return 102.0f;
	case LCY_NOISE_BEEP:       return 84.0f;
	case LCY_NOISE_REFUSED:    return 88.0f;
	case LCY_NOISE_ACCEPTED:   return 84.0f;
	case LCY_NOISE_COMPRESSOR: return 90.0f;
	case LCY_NOISE_SNAP:       return 108.0f;
	case LCY_NOISE_LATCH:      return 88.0f;
	case LCY_NOISE_SLAM:       return 101.0f;
	default:                   return 80.0f;
	}
}

void
lcy_noise_set_force(
	LcyNoise *self,
	gfloat    force
){
	g_return_if_fail (LCY_IS_NOISE (self));

	g_atomic_int_set (&self->force, (gint)(1000.0f * CLAMP (force, 0.0f, 1.0f)));
}
