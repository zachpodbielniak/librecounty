/* lcy-intent.c - what somebody wants to do
 *
 * Copyright 2027 Zach Podbielniak
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "lcy-intent.h"

#include <math.h>

/* m/s: slower than this a car may change between ahead and back */
#define STANDS (0.6f)

gboolean
lcy_drive(
	LrgEntity3D          *car,
	const LcyDriveIntent *intent,
	gfloat                delta
){
	LrgComponent    *motor;
	LrgMotorVehicle *vehicle;
	gfloat           throttle;
	gfloat           brake;
	gfloat           steer;
	gfloat           speed;
	gfloat           most;
	gfloat           want;
	gfloat           step;
	gint             mode;

	g_return_val_if_fail (LRG_IS_ENTITY3D (car) && intent != NULL, FALSE);
	motor = lrg_entity3d_get_component (car, LRG_TYPE_MOTOR_VEHICLE_COMPONENT);
	if (motor == NULL)
		return FALSE;
	g_object_get (motor, "speed", &speed, "steer", &steer, "mode", &mode, NULL);
	throttle = brake = 0.0f;
	if (intent->ahead > 0.0f)
	{
		if (speed < -STANDS)
			brake = intent->ahead;
		else
		{
			mode = LRG_GEARBOX_MODE_DRIVE;
			throttle = intent->ahead;
		}
	}
	else if (intent->ahead < 0.0f)
	{
		if (speed > STANDS)
			brake = -intent->ahead;
		else
		{
			mode = LRG_GEARBOX_MODE_REVERSE;
			throttle = -0.6f * intent->ahead;
		}
	}
	/* full lock at a walk, a fifth of it on the highway */
	most = 1.0f / (1.0f + 0.16f * fabsf (speed));
	want = CLAMP (intent->steer, -1.0f, 1.0f) * most;
	step = (intent->steer == 0.0f ? 2.6f : 1.7f) * delta;
	steer += CLAMP (want - steer, -step, step);
	g_object_set (motor, "mode", mode, "throttle", throttle, "brake", brake, "steer", steer,
	              "hand-brake", intent->hand_brake ? 1.0f : 0.0f, NULL);
	vehicle = lrg_motor_vehicle_component_get_vehicle (LRG_MOTOR_VEHICLE_COMPONENT (motor));
	if (vehicle != NULL)
		lrg_motor_vehicle_set_low (vehicle, intent->slow);
	return TRUE;
}
