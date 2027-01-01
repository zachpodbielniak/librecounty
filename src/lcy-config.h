/* lcy-config.h - librecounty.yaml
 *
 * Copyright 2027 Zach Podbielniak
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#pragma once

#include <gio/gio.h>

#include "lcy-rules.h"

G_BEGIN_DECLS

#define LCY_TYPE_CONFIG (lcy_config_get_type ())

G_DECLARE_FINAL_TYPE (LcyConfig, lcy_config, LCY, CONFIG, GObject)

/**
 * LCY_CONFIG_ERROR:
 *
 * Errors of files that cannot be what they say.
 */
#define LCY_CONFIG_ERROR (lcy_config_error_quark ())

/**
 * LcyConfigError:
 * @LCY_CONFIG_ERROR_PARSE: it is not YAML
 * @LCY_CONFIG_ERROR_KEY: it has a key that nobody knows
 * @LCY_CONFIG_ERROR_VALUE: a value is of another kind, or too small or large
 */
typedef enum
{
	LCY_CONFIG_ERROR_PARSE,
	LCY_CONFIG_ERROR_KEY,
	LCY_CONFIG_ERROR_VALUE
} LcyConfigError;

GQuark
lcy_config_error_quark(
	void
);

/**
 * LcyVideo:
 * @width: of the window
 * @height: of the window
 * @fullscreen: whether it fills the screen
 * @quality: (type utf8): a level of LrgRenderQuality
 * @dynamic_resolution: whether the world is drawn smaller when that is too slow
 * @frame_time: ms that a picture should take then
 * @fov: vertical field of view on foot, degrees
 */
typedef struct
{
	gint     width;
	gint     height;
	gboolean fullscreen;
	gchar   *quality;
	gboolean dynamic_resolution;
	gdouble  frame_time;
	gdouble  fov;
} LcyVideo;

/**
 * LcyAudio:
 * @volume: of all, 0 to 1
 * @hearing: how much loud noise harms the ears of the player, 0 to 1
 * @ringing: how loud the ringing after it is, 0 to 1; 0 for people who have enough of their own
 */
typedef struct
{
	gdouble volume;
	gdouble hearing;
	gdouble ringing;
} LcyAudio;

/**
 * LcyControls:
 * @mouse: degrees for each pixel
 * @invert: whether the mouse looks up when it is pulled
 */
typedef struct
{
	gdouble  mouse;
	gboolean invert;
} LcyControls;

/**
 * lcy_config_new:
 *
 * Returns: (transfer full): a configuration with everything as it is without a file
 */
LcyConfig *
lcy_config_new(
	void
);

/**
 * lcy_config_new_from_data:
 * @text: YAML
 * @name: what messages call it
 * @error: return location
 *
 * Reads a configuration. What is not in it stays as it is without a file; a key
 * that is not known is an error, for it is a slip of the hand.
 *
 * Returns: (transfer full) (nullable): the configuration
 */
LcyConfig *
lcy_config_new_from_data(
	const gchar  *text,
	const gchar  *name,
	GError      **error
);

/**
 * lcy_config_load_async:
 * @path: a file
 * @cancellable: (nullable): to give up
 * @callback: called in the context of the caller
 * @user_data: for it
 *
 * Reads a file on a thread of its own: nothing that runs waits for a disk.
 */
void
lcy_config_load_async(
	const gchar         *path,
	GCancellable        *cancellable,
	GAsyncReadyCallback  callback,
	gpointer             user_data
);

/**
 * lcy_config_load_finish:
 * @result: what the callback got
 * @error: return location
 *
 * Returns: (transfer full) (nullable): the configuration
 */
LcyConfig *
lcy_config_load_finish(
	GAsyncResult  *result,
	GError       **error
);

/**
 * lcy_config_get_video:
 * @self: a configuration
 *
 * Returns: (transfer none): how it is drawn
 */
const LcyVideo *
lcy_config_get_video(
	LcyConfig *self
);

/**
 * lcy_config_get_audio:
 * @self: a configuration
 *
 * Returns: (transfer none): how it sounds
 */
const LcyAudio *
lcy_config_get_audio(
	LcyConfig *self
);

/**
 * lcy_config_get_controls:
 * @self: a configuration
 *
 * Returns: (transfer none): how it is played
 */
const LcyControls *
lcy_config_get_controls(
	LcyConfig *self
);

/**
 * lcy_config_get_rules:
 * @self: a configuration
 *
 * Returns: (transfer none): the factions, and who may hurt whom
 */
LcyRules *
lcy_config_get_rules(
	LcyConfig *self
);

G_END_DECLS
