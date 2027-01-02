/* lcy-noise.h - sounds that are worked out, not recorded
 *
 * Copyright 2027 Zach Podbielniak
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#pragma once

#include <libregnum.h>

G_BEGIN_DECLS

#define LCY_TYPE_NOISE (lcy_noise_get_type ())

G_DECLARE_FINAL_TYPE (LcyNoise, lcy_noise, LCY, NOISE, GObject)

/**
 * LcyNoiseKind:
 * @LCY_NOISE_WIND: air in trees, in gusts, and now and then a cricket
 * @LCY_NOISE_SNARL: a throat that has no use for words any more
 * @LCY_NOISE_SIREN: the piezo siren of a burglar alarm, two tones
 * @LCY_NOISE_BEEP: a key of a keypad; one beep, and it is over
 * @LCY_NOISE_REFUSED: a wrong code; over by itself
 * @LCY_NOISE_ACCEPTED: the right one; over by itself
 * @LCY_NOISE_COMPRESSOR: a small piston that fills tires
 * @LCY_NOISE_SNAP: wood breaks; over by itself
 * @LCY_NOISE_LATCH: the door of a car is opened; over by itself
 * @LCY_NOISE_SLAM: it swings shut, for half a second, and falls into its lock; over by itself
 *
 * What makes a sound.
 */
typedef enum
{
	LCY_NOISE_WIND,
	LCY_NOISE_SNARL,
	LCY_NOISE_SIREN,
	LCY_NOISE_BEEP,
	LCY_NOISE_REFUSED,
	LCY_NOISE_ACCEPTED,
	LCY_NOISE_COMPRESSOR,
	LCY_NOISE_SNAP,
	LCY_NOISE_LATCH,
	LCY_NOISE_SLAM
} LcyNoiseKind;

/**
 * lcy_noise_new:
 * @kind: what makes it
 * @seed: of this one; two of the same kind sound alike, and not the same
 *
 * An #LrgAudioSource that fills samples up to 1, which stand for
 * lcy_noise_get_level().
 *
 * Returns: (transfer full): the sound, from its beginning
 */
LcyNoise *
lcy_noise_new(
	LcyNoiseKind kind,
	guint32      seed
);

/**
 * lcy_noise_get_level:
 * @kind: what makes it
 *
 * Returns: dB, 1 m away, that a sample of 1 stands for
 */
gfloat
lcy_noise_get_level(
	LcyNoiseKind kind
);

/**
 * lcy_noise_set_force:
 * @self: a sound
 * @force: 0 to 1: how angry, or how hard it blows; any thread may say it
 */
void
lcy_noise_set_force(
	LcyNoise *self,
	gfloat    force
);

G_END_DECLS
