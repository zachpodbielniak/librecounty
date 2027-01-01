/* lcy-config.c - librecounty.yaml
 *
 * Copyright 2027 Zach Podbielniak
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 *
 * All keys are in one table: what they are called, where they go, and between
 * which numbers they may be.  A new one is a line there and one in
 * docs/systems/config.org.
 */

#include "lcy-config.h"

#include <yaml-glib.h>

struct _LcyConfig
{
	GObject     parent_instance;

	LcyVideo    video;
	LcyAudio    audio;
	LcyControls controls;
	gboolean    pvp;
	gboolean    friendly_fire;
	LcyRules   *rules;
};

G_DEFINE_FINAL_TYPE (LcyConfig, lcy_config, G_TYPE_OBJECT)

G_DEFINE_QUARK (lcy-config-error-quark, lcy_config_error)

typedef enum
{
	KEY_WHOLE,      /* gint */
	KEY_NUMBER,     /* gdouble */
	KEY_SWITCH,     /* gboolean */
	KEY_LEVEL       /* gchar *, one of the levels of quality */
} KeyKind;

typedef struct
{
	const gchar *section;
	const gchar *name;
	KeyKind      kind;
	gsize        offset;
	gdouble      least;
	gdouble      most;
} Key;

static const Key keys[] = {
	{ "video", "width", KEY_WHOLE, G_STRUCT_OFFSET (LcyConfig, video.width), 320, 7680 },
	{ "video", "height", KEY_WHOLE, G_STRUCT_OFFSET (LcyConfig, video.height), 180, 4320 },
	{ "video", "fullscreen", KEY_SWITCH, G_STRUCT_OFFSET (LcyConfig, video.fullscreen), 0, 1 },
	{ "video", "quality", KEY_LEVEL, G_STRUCT_OFFSET (LcyConfig, video.quality), 0, 0 },
	{ "video", "dynamic_resolution", KEY_SWITCH, G_STRUCT_OFFSET (LcyConfig, video.dynamic_resolution), 0, 1 },
	{ "video", "frame_time", KEY_NUMBER, G_STRUCT_OFFSET (LcyConfig, video.frame_time), 4, 100 },
	{ "video", "fov", KEY_NUMBER, G_STRUCT_OFFSET (LcyConfig, video.fov), 30, 90 },
	{ "audio", "volume", KEY_NUMBER, G_STRUCT_OFFSET (LcyConfig, audio.volume), 0, 1 },
	{ "audio", "hearing", KEY_NUMBER, G_STRUCT_OFFSET (LcyConfig, audio.hearing), 0, 1 },
	{ "audio", "ringing", KEY_NUMBER, G_STRUCT_OFFSET (LcyConfig, audio.ringing), 0, 1 },
	{ "controls", "mouse", KEY_NUMBER, G_STRUCT_OFFSET (LcyConfig, controls.mouse), 0.005, 2 },
	{ "controls", "invert", KEY_SWITCH, G_STRUCT_OFFSET (LcyConfig, controls.invert), 0, 1 },
	{ "rules", "pvp", KEY_SWITCH, G_STRUCT_OFFSET (LcyConfig, pvp), 0, 1 },
	{ "rules", "friendly_fire", KEY_SWITCH, G_STRUCT_OFFSET (LcyConfig, friendly_fire), 0, 1 },
};

static const gchar *const levels[] = { "off", "low", "medium", "high", "ultra", "photoreal", NULL };

static void
lcy_config_finalize(
	GObject *object
){
	LcyConfig *self;

	self = LCY_CONFIG (object);
	g_free (self->video.quality);
	g_clear_object (&self->rules);
	G_OBJECT_CLASS (lcy_config_parent_class)->finalize (object);
}

static void
lcy_config_class_init(
	LcyConfigClass *klass
){
	G_OBJECT_CLASS (klass)->finalize = lcy_config_finalize;
}

static void
lcy_config_init(
	LcyConfig *self
){
	self->video.width = 1280;
	self->video.height = 720;
	self->video.quality = g_strdup ("medium");
	self->video.dynamic_resolution = TRUE;
	self->video.frame_time = 33.3;
	self->video.fov = 52.0;
	self->audio.volume = 0.8;
	self->audio.hearing = 1.0;
	self->audio.ringing = 0.5;
	self->controls.mouse = 0.12;
	self->rules = lcy_rules_new ();
}

LcyConfig *
lcy_config_new(
	void
){
	return (LcyConfig *)g_object_new (LCY_TYPE_CONFIG, NULL);
}

/* Puts the text of a value where @key says; FALSE when it cannot be one. */
static gboolean
take_value(
	LcyConfig   *self,
	const Key   *key,
	const gchar *text
){
	gpointer  place;
	gdouble   number;
	gchar    *end;

	place = G_STRUCT_MEMBER_P (self, key->offset);
	if (text == NULL)
		return FALSE;
	if (key->kind == KEY_SWITCH)
	{
		if (!g_str_equal (text, "true") && !g_str_equal (text, "false"))
			return FALSE;
		*(gboolean *)place = g_str_equal (text, "true");
		return TRUE;
	}
	if (key->kind == KEY_LEVEL)
	{
		if (!g_strv_contains (levels, text))
			return FALSE;
		g_free (*(gchar **)place);
		*(gchar **)place = g_strdup (text);
		return TRUE;
	}
	end = NULL;
	number = g_ascii_strtod (text, &end);
	/* written so that a NaN fails too */
	if (end == text || *end != '\0' || !(number >= key->least && number <= key->most))
		return FALSE;
	if (key->kind == KEY_NUMBER)
		*(gdouble *)place = number;
	else
	{
		if (number != (gdouble)(gint)number)
			return FALSE;
		*(gint *)place = (gint)number;
	}
	return TRUE;
}

static const gchar *
get_text(
	YamlNode *node
){
	return node != NULL && yaml_node_get_node_type (node) == YAML_NODE_SCALAR ? yaml_node_get_scalar (node) : NULL;
}

static gboolean
read_section(
	LcyConfig    *self,
	const gchar  *section,
	YamlMapping  *mapping,
	const gchar  *name,
	GError      **error
){
	guint i;
	guint k;

	for (i = 0; i < yaml_mapping_get_size (mapping); i++)
	{
		const gchar *called;
		const gchar *text;
		const Key   *key;

		called = yaml_mapping_get_key (mapping, i);
		key = NULL;
		for (k = 0; k < G_N_ELEMENTS (keys) && key == NULL; k++)
			if (g_str_equal (keys[k].section, section) && g_strcmp0 (keys[k].name, called) == 0)
				key = &keys[k];
		if (key == NULL)
		{
			g_set_error (error, LCY_CONFIG_ERROR, LCY_CONFIG_ERROR_KEY, "%s: there is no %s.%s", name, section, called);
			return FALSE;
		}
		text = get_text (yaml_mapping_get_value (mapping, i));
		if (take_value (self, key, text))
			continue;
		if (key->kind == KEY_SWITCH)
			g_set_error (error, LCY_CONFIG_ERROR, LCY_CONFIG_ERROR_VALUE, "%s: %s.%s is true or false", name, section, called);
		else if (key->kind == KEY_LEVEL)
			g_set_error (error, LCY_CONFIG_ERROR, LCY_CONFIG_ERROR_VALUE, "%s: %s.%s is one of off, low, medium, high, ultra and photoreal", name, section, called);
		else
			g_set_error (error, LCY_CONFIG_ERROR, LCY_CONFIG_ERROR_VALUE, "%s: %s.%s is a number from %g to %g", name, section, called, key->least, key->most);
		return FALSE;
	}
	return TRUE;
}

/* "factions: {name: {other: hostile}}"; all names are taken first, so that their order is nothing. */
static gboolean
read_factions(
	LcyConfig    *self,
	YamlMapping  *mapping,
	const gchar  *name,
	GError      **error
){
	guint i;
	guint k;

	for (i = 0; i < yaml_mapping_get_size (mapping); i++)
		lcy_rules_add_faction (self->rules, yaml_mapping_get_key (mapping, i));
	for (i = 0; i < yaml_mapping_get_size (mapping); i++)
	{
		const gchar *who;
		YamlNode    *node;
		YamlMapping *toward;

		who = yaml_mapping_get_key (mapping, i);
		node = yaml_mapping_get_value (mapping, i);
		if (yaml_node_get_node_type (node) == YAML_NODE_NULL)
			continue;
		toward = yaml_node_get_node_type (node) == YAML_NODE_MAPPING ? yaml_node_get_mapping (node) : NULL;
		if (toward == NULL)
		{
			g_set_error (error, LCY_CONFIG_ERROR, LCY_CONFIG_ERROR_VALUE, "%s: factions.%s says what it thinks of others, or nothing", name, who);
			return FALSE;
		}
		for (k = 0; k < yaml_mapping_get_size (toward); k++)
		{
			const gchar *other;
			const gchar *text;
			LcyRelation  relation;

			other = yaml_mapping_get_key (toward, k);
			text = get_text (yaml_mapping_get_value (toward, k));
			if (g_strcmp0 (text, "hostile") == 0)
				relation = LCY_RELATION_HOSTILE;
			else if (g_strcmp0 (text, "friendly") == 0)
				relation = LCY_RELATION_FRIENDLY;
			else if (g_strcmp0 (text, "neutral") == 0)
				relation = LCY_RELATION_NEUTRAL;
			else
			{
				g_set_error (error, LCY_CONFIG_ERROR, LCY_CONFIG_ERROR_VALUE, "%s: factions.%s.%s is hostile, neutral or friendly", name, who, other);
				return FALSE;
			}
			if (!lcy_rules_set_relation (self->rules, who, other, relation))
			{
				g_set_error (error, LCY_CONFIG_ERROR, LCY_CONFIG_ERROR_KEY, "%s: factions.%s: there is no other faction %s", name, who, other);
				return FALSE;
			}
		}
	}
	return TRUE;
}

LcyConfig *
lcy_config_new_from_data(
	const gchar  *text,
	const gchar  *name,
	GError      **error
){
	g_autoptr(LcyConfig)  self = NULL;
	g_autoptr(YamlParser) parser = NULL;
	g_autoptr(GError)     local = NULL;
	YamlNode             *root;
	YamlMapping          *mapping;
	guint                 i;

	g_return_val_if_fail (text != NULL && name != NULL, NULL);
	self = lcy_config_new ();
	parser = yaml_parser_new ();
	if (!yaml_parser_load_from_data (parser, text, -1, &local))
	{
		g_set_error (error, LCY_CONFIG_ERROR, LCY_CONFIG_ERROR_PARSE, "%s: %s", name, local != NULL ? local->message : "cannot be read");
		return NULL;
	}
	root = yaml_parser_get_root (parser);
	/* an empty file says nothing, which is fine */
	if (root == NULL || yaml_node_get_node_type (root) == YAML_NODE_NULL)
		return (LcyConfig *)g_steal_pointer (&self);
	if (yaml_node_get_node_type (root) != YAML_NODE_MAPPING)
	{
		g_set_error (error, LCY_CONFIG_ERROR, LCY_CONFIG_ERROR_VALUE, "%s: it is a mapping of sections", name);
		return NULL;
	}
	mapping = yaml_node_get_mapping (root);
	for (i = 0; i < yaml_mapping_get_size (mapping); i++)
	{
		const gchar *section;
		YamlNode    *node;
		gboolean     known;
		guint        k;

		section = yaml_mapping_get_key (mapping, i);
		node = yaml_mapping_get_value (mapping, i);
		known = g_str_equal (section, "factions");
		for (k = 0; k < G_N_ELEMENTS (keys) && !known; k++)
			known = g_str_equal (keys[k].section, section);
		if (!known)
		{
			g_set_error (error, LCY_CONFIG_ERROR, LCY_CONFIG_ERROR_KEY, "%s: there is no section %s", name, section);
			return NULL;
		}
		if (yaml_node_get_node_type (node) == YAML_NODE_NULL)
			continue;
		if (yaml_node_get_node_type (node) != YAML_NODE_MAPPING)
		{
			g_set_error (error, LCY_CONFIG_ERROR, LCY_CONFIG_ERROR_VALUE, "%s: %s has keys below it", name, section);
			return NULL;
		}
		if (g_str_equal (section, "factions") ? !read_factions (self, yaml_node_get_mapping (node), name, error)
		                                      : !read_section (self, section, yaml_node_get_mapping (node), name, error))
			return NULL;
	}
	lcy_rules_set_pvp (self->rules, self->pvp);
	lcy_rules_set_friendly_fire (self->rules, self->friendly_fire);
	return (LcyConfig *)g_steal_pointer (&self);
}

/* On a thread of its own, where waiting for a file harms nobody. */
static void
load_on_worker(
	GTask        *task,
	gpointer      source,
	gpointer      data,
	GCancellable *cancellable
){
	g_autofree gchar *text = NULL;
	GError           *error = NULL;
	LcyConfig        *config;

	(void)source;
	(void)cancellable;
	if (g_task_return_error_if_cancelled (task))
		return;
	if (!g_file_get_contents ((const gchar *)data, &text, NULL, &error))
	{
		g_task_return_error (task, error);
		return;
	}
	config = lcy_config_new_from_data (text, (const gchar *)data, &error);
	if (config == NULL)
		g_task_return_error (task, error);
	else
		g_task_return_pointer (task, config, g_object_unref);
}

void
lcy_config_load_async(
	const gchar         *path,
	GCancellable        *cancellable,
	GAsyncReadyCallback  callback,
	gpointer             user_data
){
	g_autoptr(GTask) task = NULL;

	g_return_if_fail (path != NULL);
	task = g_task_new (NULL, cancellable, callback, user_data);
	g_task_set_source_tag (task, lcy_config_load_async);
	g_task_set_task_data (task, g_strdup (path), g_free);
	g_task_run_in_thread (task, load_on_worker);
}

LcyConfig *
lcy_config_load_finish(
	GAsyncResult  *result,
	GError       **error
){
	g_return_val_if_fail (g_task_is_valid (result, NULL), NULL);
	return (LcyConfig *)g_task_propagate_pointer (G_TASK (result), error);
}

const LcyVideo *
lcy_config_get_video(
	LcyConfig *self
){
	g_return_val_if_fail (LCY_IS_CONFIG (self), NULL);
	return &self->video;
}

const LcyAudio *
lcy_config_get_audio(
	LcyConfig *self
){
	g_return_val_if_fail (LCY_IS_CONFIG (self), NULL);
	return &self->audio;
}

const LcyControls *
lcy_config_get_controls(
	LcyConfig *self
){
	g_return_val_if_fail (LCY_IS_CONFIG (self), NULL);
	return &self->controls;
}

LcyRules *
lcy_config_get_rules(
	LcyConfig *self
){
	g_return_val_if_fail (LCY_IS_CONFIG (self), NULL);
	return self->rules;
}
