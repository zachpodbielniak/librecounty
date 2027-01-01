/* lcy-intent.h - what somebody wants to do
 *
 * Copyright 2027 Zach Podbielniak
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 *
 * Everything that is played goes through this: keys, a script, a network.  What
 * decides what happens reads intents and never a keyboard.
 */

#pragma once

#include <libregnum.h>

G_BEGIN_DECLS

/**
 * LcyDriveIntent:
 * @ahead: -1 to 1: backward or forward
 * @steer: -1 to 1: left or right
 * @hand_brake: whether the hand brake is pulled
 * @slow: whether the low range is wanted
 *
 * What somebody at a wheel wants.
 */
typedef struct
{
	gfloat   ahead;
	gfloat   steer;
	gboolean hand_brake;
	gboolean slow;
} LcyDriveIntent;

/**
 * LcyWalkIntent:
 * @move: (array fixed-size=2): where they want to go, metres a second along x and z
 * @look: (array fixed-size=3): what they look at, and aim at
 * @looks: whether @look counts; without it they look where they go
 * @low: whether they want to stay low
 * @aims: whether the gun is up
 * @fires: whether the trigger is pulled
 * @grabs: whether bare hands are to take hold of whoever is in front
 * @searches: whether they kneel down and go through what is there
 * @points: whether a finger is out for a keypad
 * @lights: whether their flashlight is on
 *
 * What somebody on their feet wants.
 */
typedef struct
{
	gfloat   move[2];
	gfloat   look[3];
	gboolean looks;
	gboolean low;
	gboolean aims;
	gboolean fires;
	gboolean grabs;
	gboolean searches;
	gboolean points;
	gboolean lights;
} LcyWalkIntent;

/**
 * lcy_drive:
 * @car: an entity with a `motor-vehicle3d`
 * @intent: what its driver wants
 * @delta: seconds of this step
 *
 * Works the pedals, the lever and the wheel, before a step.  Backward brakes as long as
 * the car goes ahead, and puts it into reverse when it stands; a wheel is turned as fast
 * as arms turn one, and less far at speed.
 *
 * Returns: %FALSE when @car is no car
 */
gboolean
lcy_drive(
	LrgEntity3D          *car,
	const LcyDriveIntent *intent,
	gfloat                delta
);

G_END_DECLS
