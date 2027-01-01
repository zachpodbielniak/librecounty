/* lcy-chapter.c - a place with what happens there, as data
 *
 * Copyright 2027 Zach Podbielniak
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "lcy-chapter.h"

#include <math.h>
#include <string.h>
#include <yaml-glib.h>

#include "lcy-config.h"

typedef enum
{
	CUE_SET,        /* a property of a component, or of an entity */
	CUE_TIRES,      /* air in all tires of a car */
	CUE_LAMPS,      /* lamps that follow no switch */
	CUE_ORDER,      /* somebody is told what to do */
	CUE_WAKE,       /* one of the infected has noticed something */
	CUE_NOISE       /* something is heard */
} CueKind;

typedef struct
{
	gdouble  at;
	CueKind  kind;
	gchar   *entity;
	gchar   *component;     /* as levels call it */
	gchar   *property;
	gchar   *value;
	gdouble  number;
	gfloat   place[3];
	LcyOrder order;         /* its follow is in value */
} Cue;

typedef struct
{
	gchar    *name;
	gchar    *faction;
	LcyMind   mind;
	gboolean  awake;
	gdouble   tough;
} Role;

typedef enum
{
	CAMERA_CHASE,   /* behind somebody, and lags */
	CAMERA_BESIDE,  /* at a place in the frame of somebody */
	CAMERA_FIXED    /* stands somewhere */
} CameraKind;

typedef struct
{
	gdouble     from;
	CameraKind  kind;
	gchar      *of;
	gfloat      eye[3];     /* ahead, up and right of it; or a place */
	gfloat      to[3];      /* what it looks at, the same way */
	gfloat      fov;
	gboolean    looks;      /* a fixed one that turns after @of */
} Camera;

typedef struct
{
	gdouble  from;
	gdouble  until;
	gchar   *who;
	gchar   *says;
} Line;

struct _LcyChapter
{
	GObject    parent_instance;

	gchar     *level;
	gdouble    length;
	GArray    *cues;
	GArray    *cameras;
	GArray    *lines;
	GArray    *roles;

	/* of the camera that follows */
	guint      shot;
	gfloat     ahead[2];
	gfloat     eye[3];
	gfloat     target[3];
	gboolean   begun;
};

G_DEFINE_FINAL_TYPE (LcyChapter, lcy_chapter, G_TYPE_OBJECT)

static void
cue_clear(
	gpointer data
){
	Cue *cue;

	cue = (Cue *)data;
	g_free (cue->entity);
	g_free (cue->component);
	g_free (cue->property);
	g_free (cue->value);
}

static void
role_clear(
	gpointer data
){
	Role *role = (Role *)data;

	g_free (role->name);
	g_free (role->faction);
}

static void
camera_clear(
	gpointer data
){
	g_free (((Camera *)data)->of);
}

static void
line_clear(
	gpointer data
){
	g_free (((Line *)data)->who);
	g_free (((Line *)data)->says);
}

static void
lcy_chapter_finalize(
	GObject *object
){
	LcyChapter *self;

	self = LCY_CHAPTER (object);
	g_free (self->level);
	g_array_unref (self->cues);
	g_array_unref (self->cameras);
	g_array_unref (self->lines);
	g_array_unref (self->roles);
	G_OBJECT_CLASS (lcy_chapter_parent_class)->finalize (object);
}

static void
lcy_chapter_class_init(
	LcyChapterClass *klass
){
	G_OBJECT_CLASS (klass)->finalize = lcy_chapter_finalize;
}

static void
lcy_chapter_init(
	LcyChapter *self
){
	self->cues = g_array_new (FALSE, TRUE, sizeof (Cue));
	g_array_set_clear_func (self->cues, cue_clear);
	self->cameras = g_array_new (FALSE, TRUE, sizeof (Camera));
	g_array_set_clear_func (self->cameras, camera_clear);
	self->lines = g_array_new (FALSE, TRUE, sizeof (Line));
	g_array_set_clear_func (self->lines, line_clear);
	self->roles = g_array_new (FALSE, TRUE, sizeof (Role));
	g_array_set_clear_func (self->roles, role_clear);
	self->shot = G_MAXUINT;
}

/* ==========================================================================
 * The file
 * ========================================================================== */

static const gchar *
get_text(
	YamlMapping *mapping,
	const gchar *key
){
	YamlNode *node;

	node = yaml_mapping_get_member (mapping, key);
	return node != NULL && yaml_node_get_node_type (node) == YAML_NODE_SCALAR ? yaml_node_get_scalar (node) : NULL;
}

/* A number, or FALSE when there is something else; @out stays when there is nothing. */
static gboolean
get_number(
	YamlMapping *mapping,
	const gchar *key,
	gdouble     *out
){
	const gchar *text;
	gchar       *end;
	gdouble      number;

	if (!yaml_mapping_has_member (mapping, key))
		return TRUE;
	text = get_text (mapping, key);
	if (text == NULL)
		return FALSE;
	end = NULL;
	number = g_ascii_strtod (text, &end);
	if (end == text || *end != '\0' || !isfinite (number))
		return FALSE;
	*out = number;
	return TRUE;
}

static gboolean
get_point(
	YamlMapping *mapping,
	const gchar *key,
	gfloat      *out
){
	YamlNode     *node;
	YamlSequence *list;
	guint         i;

	node = yaml_mapping_get_member (mapping, key);
	if (node == NULL)
		return TRUE;
	list = yaml_node_get_node_type (node) == YAML_NODE_SEQUENCE ? yaml_node_get_sequence (node) : NULL;
	if (list == NULL || yaml_sequence_get_length (list) != 3)
		return FALSE;
	for (i = 0; i < 3; i++)
	{
		const gchar *text;
		gchar       *end;

		node = yaml_sequence_get_element (list, i);
		text = yaml_node_get_node_type (node) == YAML_NODE_SCALAR ? yaml_node_get_scalar (node) : NULL;
		end = NULL;
		out[i] = text != NULL ? (gfloat)g_ascii_strtod (text, &end) : 0.0f;
		if (text == NULL || end == text || *end != '\0' || !isfinite (out[i]))
			return FALSE;
	}
	return TRUE;
}

/* Whether @mapping has only the keys in @known, with spaces between them. */
static gboolean
has_only(
	YamlMapping  *mapping,
	const gchar  *known,
	const gchar  *place,
	GError      **error
){
	g_auto(GStrv) names = NULL;
	guint         i;

	names = g_strsplit (known, " ", -1);
	for (i = 0; i < yaml_mapping_get_size (mapping); i++)
		if (!g_strv_contains ((const gchar *const *)names, yaml_mapping_get_key (mapping, i)))
		{
			g_set_error (error, LCY_CONFIG_ERROR, LCY_CONFIG_ERROR_KEY, "%s: there is no key %s", place, yaml_mapping_get_key (mapping, i));
			return FALSE;
		}
	return TRUE;
}

static gboolean
complain(
	GError      **error,
	const gchar  *place,
	const gchar  *what
){
	g_set_error (error, LCY_CONFIG_ERROR, LCY_CONFIG_ERROR_VALUE, "%s: %s", place, what);
	return FALSE;
}

static gboolean
get_flag(
	YamlMapping *mapping,
	const gchar *key
){
	return g_strcmp0 (get_text (mapping, key), "true") == 0;
}

/* "{at: 3, order: Mara, go: [[1, 2], [4, 2]], pace: 1.4, fights: true}": all of what
 * somebody does from then on */
static gboolean
read_order(
	Cue          *cue,
	YamlMapping  *mapping,
	const gchar  *place,
	GError      **error
){
	YamlNode     *node;
	YamlSequence *list;
	gdouble       pace;
	guint         i;

	pace = 1.4;
	if (!get_number (mapping, "pace", &pace) || pace <= 0.0 || pace > 6.0)
		return complain (error, place, "pace is metres a second, up to 6");
	cue->order.pace = (gfloat)pace;
	node = yaml_mapping_get_member (mapping, "go");
	if (node != NULL)
	{
		list = yaml_node_get_node_type (node) == YAML_NODE_SEQUENCE ? yaml_node_get_sequence (node) : NULL;
		if (list == NULL || yaml_sequence_get_length (list) > LCY_ORDER_PLACES)
			return complain (error, place, "go is a list of at most 12 places, [x, z] each");
		for (i = 0; i < yaml_sequence_get_length (list); i++)
		{
			YamlNode     *item = yaml_sequence_get_element (list, i);
			YamlSequence *pair = yaml_node_get_node_type (item) == YAML_NODE_SEQUENCE ? yaml_node_get_sequence (item) : NULL;
			guint         k;

			if (pair == NULL || yaml_sequence_get_length (pair) != 2)
				return complain (error, place, "go is a list of places, [x, z] each");
			for (k = 0; k < 2; k++)
				cue->order.places[i][k] = (gfloat)g_ascii_strtod (yaml_node_get_scalar (yaml_sequence_get_element (pair, k)), NULL);
			cue->order.n_places++;
		}
	}
	cue->order.looks = yaml_mapping_has_member (mapping, "look");
	if (!get_point (mapping, "look", cue->order.look))
		return complain (error, place, "look is three numbers");
	cue->value = g_strdup (get_text (mapping, "follow"));
	cue->order.low = get_flag (mapping, "low");
	cue->order.ready = get_flag (mapping, "ready");
	cue->order.fights = get_flag (mapping, "fights");
	cue->order.searches = get_flag (mapping, "searches");
	cue->order.points = get_flag (mapping, "points");
	return TRUE;
}

/* "{name: Mara, faction: wayfarers, mind: led}" */
static gboolean
read_role(
	LcyChapter   *self,
	YamlMapping  *mapping,
	const gchar  *place,
	GError      **error
){
	Role         role;
	const gchar *mind;

	memset (&role, 0, sizeof role);
	if (!has_only (mapping, "name faction mind awake tough", place, error))
		return FALSE;
	if (get_text (mapping, "name") == NULL || get_text (mapping, "faction") == NULL)
		return complain (error, place, "somebody has a name and a faction");
	mind = get_text (mapping, "mind");
	if (g_strcmp0 (mind, "led") == 0)
		role.mind = LCY_MIND_LED;
	else if (g_strcmp0 (mind, "infected") == 0)
		role.mind = LCY_MIND_INFECTED;
	else
		return complain (error, place, "mind is led or infected");
	role.tough = 1.0;
	if (!get_number (mapping, "tough", &role.tough) || role.tough < 0.0)
		return complain (error, place, "tough is a number, 1 for a person, 0 for who cannot be hurt");
	role.awake = get_flag (mapping, "awake");
	role.name = g_strdup (get_text (mapping, "name"));
	role.faction = g_strdup (get_text (mapping, "faction"));
	g_array_append_val (self->roles, role);
	return TRUE;
}

/* "{at: 3, set: Lead.motor-driver3d.job, to: follow}", "{at: 0, tires: Truck, kpa: 95}", "{at: 2, lamps: Truck.pod-, to: true}" */
static gboolean
read_cue(
	LcyChapter   *self,
	YamlMapping  *mapping,
	const gchar  *place,
	GError      **error
){
	Cue           cue;
	const gchar  *what;
	g_auto(GStrv) parts = NULL;

	memset (&cue, 0, sizeof cue);
	if (!has_only (mapping, "at set tires lamps to kpa order go pace follow look low ready fights searches points wake noise reach", place, error))
		return FALSE;
	if (!get_number (mapping, "at", &cue.at) || cue.at < 0.0)
		return complain (error, place, "at is a number of seconds");
	if ((what = get_text (mapping, "order")) != NULL)
	{
		cue.kind = CUE_ORDER;
		if (!read_order (&cue, mapping, place, error))
			return FALSE;
		cue.entity = g_strdup (what);
		g_array_append_val (self->cues, cue);
		return TRUE;
	}
	if ((what = get_text (mapping, "wake")) != NULL)
	{
		cue.kind = CUE_WAKE;
		cue.entity = g_strdup (what);
		g_array_append_val (self->cues, cue);
		return TRUE;
	}
	if (yaml_mapping_has_member (mapping, "noise"))
	{
		cue.kind = CUE_NOISE;
		cue.number = 40.0;
		if (!get_point (mapping, "noise", cue.place) || !get_number (mapping, "reach", &cue.number))
			return complain (error, place, "noise is a place, and reach how far it is heard");
		g_array_append_val (self->cues, cue);
		return TRUE;
	}
	if ((what = get_text (mapping, "tires")) != NULL)
	{
		cue.kind = CUE_TIRES;
		if (!get_number (mapping, "kpa", &cue.number) || cue.number < 5.0 || cue.number > 1000.0)
			return complain (error, place, "kpa is the air in the tires, 5 to 1000");
		cue.entity = g_strdup (what);
		g_array_append_val (self->cues, cue);
		return TRUE;
	}
	if ((what = get_text (mapping, "lamps")) != NULL)
	{
		parts = g_strsplit (what, ".", 2);
		if (g_strv_length (parts) != 2 || get_text (mapping, "to") == NULL)
			return complain (error, place, "lamps is an entity, a dot, and what names of lamps begin with; to is true or false");
		cue.kind = CUE_LAMPS;
		cue.entity = g_strdup (parts[0]);
		cue.property = g_strdup (parts[1]);
		cue.number = g_str_equal (get_text (mapping, "to"), "true") ? 1.0 : 0.0;
		g_array_append_val (self->cues, cue);
		return TRUE;
	}
	what = get_text (mapping, "set");
	if (what == NULL || get_text (mapping, "to") == NULL)
		return complain (error, place, "a cue has set and to, tires and kpa, or lamps and to");
	parts = g_strsplit (what, ".", 3);
	if (g_strv_length (parts) != 3)
		return complain (error, place, "set is an entity, a component and a property with dots between them");
	cue.kind = CUE_SET;
	cue.entity = g_strdup (parts[0]);
	cue.component = g_strdup (parts[1]);
	cue.property = g_strdup (parts[2]);
	cue.value = g_strdup (get_text (mapping, "to"));
	g_array_append_val (self->cues, cue);
	return TRUE;
}

static gboolean
read_camera(
	LcyChapter   *self,
	YamlMapping  *mapping,
	const gchar  *place,
	GError      **error
){
	Camera       camera;
	const gchar *kind;
	gdouble      fov;

	memset (&camera, 0, sizeof camera);
	if (!has_only (mapping, "from kind of eye to fov looks", place, error))
		return FALSE;
	kind = get_text (mapping, "kind");
	if (g_strcmp0 (kind, "chase") == 0)
	{
		const gfloat eye[3] = { -8.2f, 3.3f, 0.5f }, to[3] = { 3.0f, 1.3f, 0.0f };

		camera.kind = CAMERA_CHASE;
		memcpy (camera.eye, eye, sizeof eye);
		memcpy (camera.to, to, sizeof to);
	}
	else if (g_strcmp0 (kind, "beside") == 0)
		camera.kind = CAMERA_BESIDE;
	else if (g_strcmp0 (kind, "fixed") == 0)
		camera.kind = CAMERA_FIXED;
	else
		return complain (error, place, "kind is chase, beside or fixed");
	fov = 50.0;
	if (!get_number (mapping, "from", &camera.from) || camera.from < 0.0)
		return complain (error, place, "from is a number of seconds");
	if (!get_number (mapping, "fov", &fov) || fov < 2.0 || fov > 120.0)
		return complain (error, place, "fov is a number from 2 to 120");
	if (!get_point (mapping, "eye", camera.eye) || !get_point (mapping, "to", camera.to))
		return complain (error, place, "eye and to are three numbers each");
	camera.fov = (gfloat)fov;
	camera.looks = g_strcmp0 (get_text (mapping, "looks"), "true") == 0;
	if (get_text (mapping, "of") == NULL && (camera.kind != CAMERA_FIXED || camera.looks))
		return complain (error, place, "of names whom it follows");
	if (self->cameras->len > 0 && camera.from <= g_array_index (self->cameras, Camera, self->cameras->len - 1).from)
		return complain (error, place, "cameras are in the order of their time");
	camera.of = g_strdup (get_text (mapping, "of"));
	g_array_append_val (self->cameras, camera);
	return TRUE;
}

static gboolean
read_line(
	LcyChapter   *self,
	YamlMapping  *mapping,
	const gchar  *place,
	GError      **error
){
	Line line;

	memset (&line, 0, sizeof line);
	if (!has_only (mapping, "from until who says", place, error))
		return FALSE;
	if (!get_number (mapping, "from", &line.from) || !get_number (mapping, "until", &line.until) || line.until <= line.from)
		return complain (error, place, "from and until are seconds, one after the other");
	if (get_text (mapping, "says") == NULL)
		return complain (error, place, "says is what is said");
	line.who = g_strdup (get_text (mapping, "who"));
	line.says = g_strdup (get_text (mapping, "says"));
	g_array_append_val (self->lines, line);
	return TRUE;
}

typedef gboolean (*ReadFunc) (LcyChapter *self, YamlMapping *mapping, const gchar *place, GError **error);

static gboolean
read_list(
	LcyChapter   *self,
	YamlMapping  *root,
	const gchar  *key,
	ReadFunc      read,
	const gchar  *name,
	GError      **error
){
	YamlNode     *node;
	YamlSequence *list;
	guint         i;

	node = yaml_mapping_get_member (root, key);
	if (node == NULL || yaml_node_get_node_type (node) == YAML_NODE_NULL)
		return TRUE;
	list = yaml_node_get_node_type (node) == YAML_NODE_SEQUENCE ? yaml_node_get_sequence (node) : NULL;
	for (i = 0; list != NULL && i < yaml_sequence_get_length (list); i++)
	{
		g_autofree gchar *place = NULL;
		YamlNode         *item;

		place = g_strdup_printf ("%s: %s[%u]", name, key, i);
		item = yaml_sequence_get_element (list, i);
		if (yaml_node_get_node_type (item) != YAML_NODE_MAPPING)
			return complain (error, place, "it is a mapping");
		if (!read (self, yaml_node_get_mapping (item), place, error))
			return FALSE;
	}
	return list != NULL || complain (error, name, "cues, cameras, lines and people are lists");
}

static gint
compare_cues(
	gconstpointer a,
	gconstpointer b
){
	const gdouble one = ((const Cue *)a)->at;
	const gdouble two = ((const Cue *)b)->at;

	return one < two ? -1 : one > two ? 1 : 0;
}

LcyChapter *
lcy_chapter_new_from_data(
	const gchar  *text,
	const gchar  *name,
	GError      **error
){
	g_autoptr(LcyChapter) self = NULL;
	g_autoptr(YamlParser) parser = NULL;
	g_autoptr(GError)     local = NULL;
	YamlNode             *root;
	YamlMapping          *mapping;

	self = (LcyChapter *)g_object_new (LCY_TYPE_CHAPTER, NULL);
	parser = yaml_parser_new ();
	if (!yaml_parser_load_from_data (parser, text, -1, &local))
	{
		g_set_error (error, LCY_CONFIG_ERROR, LCY_CONFIG_ERROR_PARSE, "%s: %s", name, local != NULL ? local->message : "cannot be read");
		return NULL;
	}
	root = yaml_parser_get_root (parser);
	if (root == NULL || yaml_node_get_node_type (root) != YAML_NODE_MAPPING)
	{
		(void)complain (error, name, "a chapter is a mapping");
		return NULL;
	}
	mapping = yaml_node_get_mapping (root);
	if (!has_only (mapping, "level length cues cameras lines people", name, error))
		return NULL;
	self->level = g_strdup (get_text (mapping, "level"));
	if (self->level == NULL)
	{
		(void)complain (error, name, "level names a level");
		return NULL;
	}
	self->length = 10.0;
	if (!get_number (mapping, "length", &self->length) || self->length <= 0.0 || self->length > 3600.0)
	{
		(void)complain (error, name, "length is a number of seconds");
		return NULL;
	}
	if (!read_list (self, mapping, "cues", read_cue, name, error) || !read_list (self, mapping, "cameras", read_camera, name, error)
	    || !read_list (self, mapping, "lines", read_line, name, error) || !read_list (self, mapping, "people", read_role, name, error))
		return NULL;
	if (self->cameras->len == 0)
	{
		(void)complain (error, name, "it has no camera");
		return NULL;
	}
	/* those of one moment stay in the order of the file */
	g_array_sort (self->cues, compare_cues);
	return (LcyChapter *)g_steal_pointer (&self);
}

LcyChapter *
lcy_chapter_new_from_file(
	const gchar  *path,
	GError      **error
){
	g_autofree gchar *text = NULL;
	g_autofree gchar *name = NULL;

	if (!g_file_get_contents (path, &text, NULL, error))
		return NULL;
	name = g_path_get_basename (path);
	return lcy_chapter_new_from_data (text, name, error);
}

const gchar *
lcy_chapter_get_level(
	LcyChapter *self
){
	g_return_val_if_fail (LCY_IS_CHAPTER (self), NULL);
	return self->level;
}

gdouble
lcy_chapter_get_length(
	LcyChapter *self
){
	g_return_val_if_fail (LCY_IS_CHAPTER (self), 0.0);
	return self->length;
}

/* ==========================================================================
 * Cues
 * ========================================================================== */

/* Sets a property from a text, as levels do. */
static gboolean
set_from_text(
	GObject      *object,
	const Cue    *cue,
	GError      **error
){
	GParamSpec *spec;
	g_auto(GValue) value = G_VALUE_INIT;
	gdouble        number;

	spec = g_object_class_find_property (G_OBJECT_GET_CLASS (object), cue->property);
	if (spec == NULL || !(spec->flags & G_PARAM_WRITABLE))
	{
		g_set_error (error, LCY_CONFIG_ERROR, LCY_CONFIG_ERROR_KEY, "%s.%s has no property %s", cue->entity, cue->component, cue->property);
		return FALSE;
	}
	g_value_init (&value, G_PARAM_SPEC_VALUE_TYPE (spec));
	number = g_ascii_strtod (cue->value, NULL);
	if (G_IS_PARAM_SPEC_ENUM (spec))
	{
		GEnumValue *nick;

		nick = g_enum_get_value_by_nick (G_PARAM_SPEC_ENUM (spec)->enum_class, cue->value);
		if (nick == NULL)
		{
			g_set_error (error, LCY_CONFIG_ERROR, LCY_CONFIG_ERROR_VALUE, "%s.%s.%s cannot be %s", cue->entity, cue->component, cue->property, cue->value);
			return FALSE;
		}
		g_value_set_enum (&value, nick->value);
	}
	else if (G_VALUE_HOLDS_BOOLEAN (&value))
		g_value_set_boolean (&value, g_str_equal (cue->value, "true"));
	else if (G_VALUE_HOLDS_STRING (&value))
		g_value_set_string (&value, cue->value);
	else if (G_VALUE_HOLDS_FLOAT (&value))
		g_value_set_float (&value, (gfloat)number);
	else if (G_VALUE_HOLDS_DOUBLE (&value))
		g_value_set_double (&value, number);
	else if (G_VALUE_HOLDS_INT (&value))
		g_value_set_int (&value, (gint)number);
	else if (G_VALUE_HOLDS_UINT (&value))
		g_value_set_uint (&value, (guint)number);
	else
	{
		g_set_error (error, LCY_CONFIG_ERROR, LCY_CONFIG_ERROR_VALUE, "%s.%s.%s cannot be set by a text", cue->entity, cue->component, cue->property);
		return FALSE;
	}
	g_object_set_property (object, cue->property, &value);
	return TRUE;
}

static gboolean
do_cue(
	const Cue  *cue,
	LcyStage   *stage,
	GError    **error
){
	LrgEntity3D  *entity;
	LrgComponent *component;
	GType         type;
	guint         i;

	if (cue->kind == CUE_ORDER || cue->kind == CUE_WAKE || cue->kind == CUE_NOISE)
	{
		LcySession *session = lcy_stage_get_session (stage);
		LcyOrder    order = cue->order;

		/* a stage without people, as one to look at only, has nobody to tell */
		if (session == NULL)
			return TRUE;
		order.follow = cue->value;
		if (cue->kind == CUE_NOISE)
			lcy_session_make_noise (session, cue->place, (gfloat)cue->number);
		else if (cue->kind == CUE_ORDER ? !lcy_session_order (session, cue->entity, &order) : !lcy_session_wake (session, cue->entity))
		{
			g_set_error (error, LCY_CONFIG_ERROR, LCY_CONFIG_ERROR_KEY, "nobody here is called %s", cue->entity);
			return FALSE;
		}
		return TRUE;
	}
	entity = lrg_world3d_find_by_name (lcy_stage_get_world (stage), cue->entity);
	if (entity == NULL)
	{
		g_set_error (error, LCY_CONFIG_ERROR, LCY_CONFIG_ERROR_KEY, "there is no %s in the level", cue->entity);
		return FALSE;
	}
	if (cue->kind == CUE_LAMPS)
	{
		(void)lcy_stage_light_all (stage, cue->entity, cue->property, cue->number > 0.0);
		return TRUE;
	}
	if (cue->kind == CUE_TIRES)
	{
		LrgMotorVehicle *vehicle;

		component = lrg_entity3d_get_component (entity, LRG_TYPE_MOTOR_VEHICLE_COMPONENT);
		vehicle = component != NULL ? lrg_motor_vehicle_component_get_vehicle (LRG_MOTOR_VEHICLE_COMPONENT (component)) : NULL;
		if (vehicle == NULL)
		{
			g_set_error (error, LCY_CONFIG_ERROR, LCY_CONFIG_ERROR_KEY, "%s has no tires yet", cue->entity);
			return FALSE;
		}
		for (i = 0; i < 4; i++)
			(void)lrg_tire_set_pressure (lrg_motor_vehicle_get_tire (vehicle, i / 2u, i % 2u), cue->number);
		return TRUE;
	}
	type = lrg_registry_lookup (lrg_engine_get_registry (lrg_engine_get_default ()), cue->component);
	component = type != G_TYPE_INVALID ? lrg_entity3d_get_component (entity, type) : NULL;
	if (component == NULL)
	{
		g_set_error (error, LCY_CONFIG_ERROR, LCY_CONFIG_ERROR_KEY, "%s has no %s", cue->entity, cue->component);
		return FALSE;
	}
	return set_from_text (G_OBJECT (component), cue, error);
}

gboolean
lcy_chapter_populate(
	LcyChapter  *self,
	LcyStage    *stage,
	LcyRules    *rules,
	GError     **error
){
	g_autoptr(LcySession) session = NULL;
	guint                 i;

	g_return_val_if_fail (LCY_IS_CHAPTER (self) && LCY_IS_STAGE (stage) && LCY_IS_RULES (rules), FALSE);

	if (self->roles->len == 0)
		return TRUE;
	session = lcy_session_new (lcy_stage_get_world (stage), rules, 7);
	for (i = 0; i < self->roles->len; i++)
	{
		const Role *role = &g_array_index (self->roles, Role, i);
		LcyActor   *actor;

		actor = lcy_session_add (session, role->name, role->faction, role->mind, role->awake, error);
		if (actor == NULL)
			return FALSE;
		lcy_actor_set_toughness (actor, (gfloat)role->tough);
	}
	lcy_stage_set_session (stage, session);
	return TRUE;
}

gboolean
lcy_chapter_play(
	LcyChapter  *self,
	LcyStage    *stage,
	gdouble      from,
	gdouble      to,
	GError     **error
){
	guint i;

	g_return_val_if_fail (LCY_IS_CHAPTER (self) && LCY_IS_STAGE (stage), FALSE);
	for (i = 0; i < self->cues->len; i++)
	{
		const Cue *cue;

		cue = &g_array_index (self->cues, Cue, i);
		if (cue->at >= from && cue->at < to && !do_cue (cue, stage, error))
			return FALSE;
	}
	return TRUE;
}

/* ==========================================================================
 * Cameras
 * ========================================================================== */

/* How far something lags after @delta when it makes up for 63 % of it in @time. */
static gfloat
ease(
	gdouble delta,
	gdouble time
){
	return (gfloat)(1.0 - exp (-delta / time));
}

void
lcy_chapter_look(
	LcyChapter *self,
	LcyStage   *stage,
	gdouble     time,
	gdouble     delta,
	LcyView    *view
){
	const Camera *camera;
	LrgEntity3D  *entity;
	gfloat        m[16];
	gfloat        eye[3];
	gfloat        target[3];
	guint         shot;
	guint         k;
	gboolean      cut;

	g_return_if_fail (LCY_IS_CHAPTER (self) && LCY_IS_STAGE (stage) && view != NULL);
	shot = 0;
	while (shot + 1u < self->cameras->len && g_array_index (self->cameras, Camera, shot + 1u).from <= time)
		shot++;
	camera = &g_array_index (self->cameras, Camera, shot);
	cut = shot != self->shot;
	self->shot = shot;
	entity = camera->of != NULL ? lrg_world3d_find_by_name (lcy_stage_get_world (stage), camera->of) : NULL;
	memset (m, 0, sizeof m);
	m[0] = m[5] = m[10] = m[15] = 1.0f;
	if (entity != NULL)
		lrg_entity3d_get_world_matrix (entity, m);
	if (camera->kind == CAMERA_FIXED)
	{
		memcpy (eye, camera->eye, sizeof eye);
		for (k = 0; k < 3; k++)
			target[k] = camera->looks ? m[12 + k] + camera->to[k] : camera->to[k];
		/* somebody who turns a camera by hand is a little late */
		if (camera->looks && !cut)
			for (k = 0; k < 3; k++)
				target[k] = self->target[k] + (target[k] - self->target[k]) * ease (delta, 0.12);
	}
	else if (camera->kind == CAMERA_BESIDE)
		for (k = 0; k < 3; k++)
		{
			eye[k] = m[12 + k] + m[k] * camera->eye[0] + m[4 + k] * camera->eye[1] + m[8 + k] * camera->eye[2];
			target[k] = m[12 + k] + m[k] * camera->to[0] + m[4 + k] * camera->to[1] + m[8 + k] * camera->to[2];
		}
	else
	{
		const gfloat long_ = MAX (hypotf (m[0], m[2]), 1e-4f);
		const gfloat way[2] = { m[0] / long_, m[2] / long_ };
		gfloat       size;
		gfloat       want[3];

		/* it turns after the car, and rides over what shakes the car */
		for (k = 0; k < 2; k++)
			self->ahead[k] = cut ? way[k] : self->ahead[k] + (way[k] - self->ahead[k]) * ease (delta, 0.55);
		size = MAX (hypotf (self->ahead[0], self->ahead[1]), 1e-4f);
		want[0] = m[12] + (self->ahead[0] * camera->eye[0] - self->ahead[1] * camera->eye[2]) / size;
		want[1] = m[13] + camera->eye[1];
		want[2] = m[14] + (self->ahead[1] * camera->eye[0] + self->ahead[0] * camera->eye[2]) / size;
		for (k = 0; k < 3; k++)
			eye[k] = cut ? want[k] : self->eye[k] + (want[k] - self->eye[k]) * ease (delta, k == 1 ? 0.30 : 0.10);
		want[0] = m[12] + (self->ahead[0] * camera->to[0] - self->ahead[1] * camera->to[2]) / size;
		want[1] = m[13] + camera->to[1];
		want[2] = m[14] + (self->ahead[1] * camera->to[0] + self->ahead[0] * camera->to[2]) / size;
		for (k = 0; k < 3; k++)
			target[k] = cut ? want[k] : self->target[k] + (want[k] - self->target[k]) * ease (delta, k == 1 ? 0.25 : 0.08);
	}
	memcpy (self->eye, eye, sizeof eye);
	memcpy (self->target, target, sizeof target);
	memcpy (view->eye, eye, sizeof eye);
	memcpy (view->target, target, sizeof target);
	view->fov = camera->fov;
	view->cut = cut;
}

const gchar *
lcy_chapter_get_subtitle(
	LcyChapter   *self,
	gdouble       time,
	const gchar **speaker
){
	guint i;

	g_return_val_if_fail (LCY_IS_CHAPTER (self), NULL);
	for (i = 0; i < self->lines->len; i++)
	{
		const Line *line;

		line = &g_array_index (self->lines, Line, i);
		if (time < line->from || time >= line->until)
			continue;
		if (speaker != NULL)
			*speaker = line->who;
		return line->says;
	}
	if (speaker != NULL)
		*speaker = NULL;
	return NULL;
}
