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

/* steps until cars have come to rest on their tires */
#define SETTLES (150u)

typedef enum
{
	CUE_SET,        /* a property of a component, or of an entity */
	CUE_TIRES,      /* air in all tires of a car */
	CUE_LAMPS,      /* lamps that follow no switch */
	CUE_ORDER,      /* somebody is told what to do */
	CUE_WAKE,       /* one of the infected has noticed something */
	CUE_NOISE,      /* something is heard */
	CUE_RIDE,       /* somebody gets into a car, or out */
	CUE_AIR,        /* a compressor fills tires */
	CUE_PLAY,       /* a sound begins */
	CUE_STOP,       /* and ends */
	CUE_TYPE,       /* somebody types on a keypad */
	CUE_OPEN,       /* a door opens */
	CUE_CLOSE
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
	gboolean  deaf;
	gdouble   tough;
	gboolean  placed;
	gfloat    at[3];
	gdouble   yaw;          /* degrees to the left of +x */
} Role;

/* Something to search. */
typedef struct
{
	gchar  *title;
	gfloat  at[3];
	gchar  *holds;          /* "muffs 1, batteries 4" */
} Box;

/* What the clock waits for. */
typedef enum
{
	GATE_NEAR,      /* who plays is somewhere */
	GATE_OUT,       /* they are out of their car */
	GATE_IN,        /* or in it */
	GATE_HAS,       /* they have a thing */
	GATE_OPEN,      /* a keypad has its code */
	GATE_CLEAR,     /* nobody awake of a faction stands */
	GATE_FULL       /* the tires of a car are full */
} GateKind;

typedef struct
{
	gdouble   at;
	GateKind  kind;
	gchar    *name;
	gfloat    place[3];
	gdouble   reach;
	gchar    *hint;
} Gate;

/* A title over the picture. */
typedef struct
{
	gdouble  from;
	gdouble  until;
	gchar   *title;
	gchar   *below;
} Card;

/* A keypad, and what its code does. */
typedef struct
{
	gchar *name;
	gchar *code;            /* NULL: another one in every game */
	gchar *opens;           /* a door */
	gchar *stops;           /* a sound */
} Lock;

/* A compressor at work. */
typedef struct
{
	gchar   *car;
	gdouble  to;            /* kPa */
	gdouble  rate;          /* kPa a second */
} Airing;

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
	gboolean    glasses;    /* through binoculars */
	gfloat      drift[3];   /* metres a second that a fixed one is moved with */
} Camera;

typedef struct
{
	gdouble  from;
	gdouble  until;
	gchar   *who;
	gchar   *says;
	LcyMood  mood;
	gboolean radio;
	LcyVoice *voice;        /* NULL when nobody has spoken it yet */
} Line;

struct _LcyChapter
{
	GObject    parent_instance;

	gchar     *level;
	gchar     *ears;
	gdouble    length;
	GArray    *cues;
	GArray    *cameras;
	GArray    *lines;
	GArray    *roles;
	GArray    *boxes;
	GArray    *locks;
	GArray    *cards;
	GArray    *gates;
	gchar     *carries;
	gchar     *player;
	gchar     *players_car;
	gdouble    fades_in;
	gdouble    fades_out;
	gboolean   steady;      /* nobody shoots: its film is levelled more */
	GArray    *airing;      /* tires that are being filled */

	/* of the camera that follows */
	guint      shot;
	gfloat     ahead[2];
	gfloat     eye[3];
	gfloat     target[3];
	gboolean   begun;
	gboolean  settled;      /* the cues of its beginning have been played */
	gfloat    near;         /* part of its way that a camera is behind somebody */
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
box_clear(
	gpointer data
){
	g_free (((Box *)data)->title);
	g_free (((Box *)data)->holds);
}

static void
gate_clear(
	gpointer data
){
	g_free (((Gate *)data)->name);
	g_free (((Gate *)data)->hint);
}

static void
card_clear(
	gpointer data
){
	g_free (((Card *)data)->title);
	g_free (((Card *)data)->below);
}

static void
lock_clear(
	gpointer data
){
	g_free (((Lock *)data)->name);
	g_free (((Lock *)data)->code);
	g_free (((Lock *)data)->opens);
	g_free (((Lock *)data)->stops);
}

static void
airing_clear(
	gpointer data
){
	g_free (((Airing *)data)->car);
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
	g_clear_object (&((Line *)data)->voice);
}

static void
lcy_chapter_finalize(
	GObject *object
){
	LcyChapter *self;

	self = LCY_CHAPTER (object);
	g_free (self->level);
	g_free (self->ears);
	g_array_unref (self->cues);
	g_array_unref (self->cameras);
	g_array_unref (self->lines);
	g_array_unref (self->roles);
	g_array_unref (self->boxes);
	g_array_unref (self->locks);
	g_array_unref (self->cards);
	g_array_unref (self->gates);
	g_free (self->carries);
	g_free (self->player);
	g_free (self->players_car);
	g_array_unref (self->airing);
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
	self->boxes = g_array_new (FALSE, TRUE, sizeof (Box));
	g_array_set_clear_func (self->boxes, box_clear);
	self->locks = g_array_new (FALSE, TRUE, sizeof (Lock));
	g_array_set_clear_func (self->locks, lock_clear);
	self->cards = g_array_new (FALSE, TRUE, sizeof (Card));
	g_array_set_clear_func (self->cards, card_clear);
	self->gates = g_array_new (FALSE, TRUE, sizeof (Gate));
	g_array_set_clear_func (self->gates, gate_clear);
	self->fades_in = 0.8;
	self->fades_out = 0.8;
	self->airing = g_array_new (FALSE, TRUE, sizeof (Airing));
	g_array_set_clear_func (self->airing, airing_clear);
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
get_flag(
	YamlMapping *mapping,
	const gchar *key
){
	return g_strcmp0 (get_text (mapping, key), "true") == 0;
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
	cue->order.lights = get_flag (mapping, "light");
	return TRUE;
}

/* "{title: Counter, at: [3, 1, 2], holds: muffs 1, batteries 4}" */
static gboolean
read_box(
	LcyChapter   *self,
	YamlMapping  *mapping,
	const gchar  *place,
	GError      **error
){
	Box           box;
	g_auto(GStrv) lots = NULL;
	guint         i;

	memset (&box, 0, sizeof box);
	if (!has_only (mapping, "title at holds", place, error))
		return FALSE;
	if (get_text (mapping, "title") == NULL || get_text (mapping, "holds") == NULL || !get_point (mapping, "at", box.at))
		return complain (error, place, "a container has a title, a place at, and what it holds");
	lots = g_strsplit (get_text (mapping, "holds"), ",", -1);
	for (i = 0; lots[i] != NULL; i++)
	{
		const gchar *number = strrchr (g_strstrip (lots[i]), ' ');

		if (number == NULL || g_ascii_strtoull (number + 1, NULL, 10) == 0)
			return complain (error, place, "holds is a list of things, each with how many: \"muffs 1, batteries 4\"");
	}
	box.title = g_strdup (get_text (mapping, "title"));
	box.holds = g_strdup (get_text (mapping, "holds"));
	g_array_append_val (self->boxes, box);
	return TRUE;
}

/* "{at: 20, out: Truck, hint: Get out}", "{at: 46, near: [14, 0.5, 0], reach: 2, hint: Go to the house}" */
static gboolean
read_gate(
	LcyChapter   *self,
	YamlMapping  *mapping,
	const gchar  *place,
	GError      **error
){
	static const gchar *const kinds[] = { "near", "out", "in", "has", "open", "clear", "full" };
	Gate                      gate;
	guint                     i;

	memset (&gate, 0, sizeof gate);
	if (!has_only (mapping, "at near reach out in has open clear full hint", place, error))
		return FALSE;
	for (i = 0; i < G_N_ELEMENTS (kinds) && !yaml_mapping_has_member (mapping, kinds[i]); i++)
		;
	gate.reach = 2.0;
	if (i == G_N_ELEMENTS (kinds) || get_text (mapping, "hint") == NULL || !get_number (mapping, "at", &gate.at) || !get_number (mapping, "reach", &gate.reach))
		return complain (error, place, "a gate has at, hint, and one of near, out, in, has, open, clear or full");
	gate.kind = (GateKind)i;
	if (gate.kind == GATE_NEAR ? !get_point (mapping, "near", gate.place) : get_text (mapping, kinds[i]) == NULL)
		return complain (error, place, "near is three numbers, the others are a name");
	gate.name = g_strdup (get_text (mapping, kinds[i]));
	gate.hint = g_strdup (get_text (mapping, "hint"));
	g_array_append_val (self->gates, gate);
	return TRUE;
}

/* "{from: 1, until: 6, title: LIBRECOUNTY, below: a tech demo}" */
static gboolean
read_card(
	LcyChapter   *self,
	YamlMapping  *mapping,
	const gchar  *place,
	GError      **error
){
	Card card;

	memset (&card, 0, sizeof card);
	if (!has_only (mapping, "from until title below", place, error))
		return FALSE;
	if (!get_number (mapping, "from", &card.from) || !get_number (mapping, "until", &card.until) || card.until <= card.from || get_text (mapping, "title") == NULL)
		return complain (error, place, "a card has a title, and from and until, one after the other");
	card.title = g_strdup (get_text (mapping, "title"));
	card.below = g_strdup (get_text (mapping, "below"));
	g_array_append_val (self->cards, card);
	return TRUE;
}

/* "{name: AlarmPad, stops: siren}": an entity of the level that looks along its +x */
static gboolean
read_lock(
	LcyChapter   *self,
	YamlMapping  *mapping,
	const gchar  *place,
	GError      **error
){
	g_autoptr(LcyKeypad) proof = NULL;
	Lock                 lock;

	if (!has_only (mapping, "name code opens stops", place, error))
		return FALSE;
	if (get_text (mapping, "name") == NULL)
		return complain (error, place, "a keypad has the name of an entity");
	if (get_text (mapping, "code") != NULL && (proof = lcy_keypad_new (get_text (mapping, "code"))) == NULL)
		return complain (error, place, "code is four digits");
	lock.name = g_strdup (get_text (mapping, "name"));
	lock.code = g_strdup (get_text (mapping, "code"));
	lock.opens = g_strdup (get_text (mapping, "opens"));
	lock.stops = g_strdup (get_text (mapping, "stops"));
	g_array_append_val (self->locks, lock);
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
	if (!has_only (mapping, "name faction mind awake tough deaf at yaw", place, error))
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
	role.placed = yaml_mapping_has_member (mapping, "at");
	if (!get_point (mapping, "at", role.at) || !get_number (mapping, "yaw", &role.yaw))
		return complain (error, place, "at is where somebody begins, three numbers, and yaw how many degrees they are turned to the left");
	role.awake = get_flag (mapping, "awake");
	role.deaf = get_flag (mapping, "deaf");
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
	if (!has_only (mapping, "at set tires lamps to kpa order go pace follow look low ready fights searches points wake noise reach ride car seat hurried light air rate play name stop from type on keys open close", place, error))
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
	if ((what = get_text (mapping, "stop")) != NULL)
	{
		cue.kind = CUE_STOP;
		cue.entity = g_strdup (what);
		g_array_append_val (self->cues, cue);
		return TRUE;
	}
	if ((what = get_text (mapping, "play")) != NULL)
	{
		static const gchar *const names[] = { "wind", "snarl", "siren", "beep", "refused", "accepted", "compressor" };
		guint                     i;

		for (i = 0; i < G_N_ELEMENTS (names) && !g_str_equal (names[i], what); i++)
			;
		if (i == G_N_ELEMENTS (names) || !yaml_mapping_has_member (mapping, "from") || !get_point (mapping, "from", cue.place))
			return complain (error, place, "play is wind, snarl, siren, beep, refused, accepted or compressor, and from is where");
		cue.kind = CUE_PLAY;
		cue.number = (gdouble)i;
		cue.entity = g_strdup (get_text (mapping, "name") != NULL ? get_text (mapping, "name") : what);
		g_array_append_val (self->cues, cue);
		return TRUE;
	}
	if ((what = get_text (mapping, "open")) != NULL || (what = get_text (mapping, "close")) != NULL)
	{
		cue.kind = get_text (mapping, "open") != NULL ? CUE_OPEN : CUE_CLOSE;
		cue.entity = g_strdup (what);
		g_array_append_val (self->cues, cue);
		return TRUE;
	}
	if ((what = get_text (mapping, "type")) != NULL)
	{
		if (get_text (mapping, "on") == NULL)
			return complain (error, place, "type is who types, on names the keypad, and keys what; without it is the right code");
		cue.kind = CUE_TYPE;
		cue.entity = g_strdup (what);
		cue.property = g_strdup (get_text (mapping, "on"));
		cue.value = g_strdup (get_text (mapping, "keys"));
		g_array_append_val (self->cues, cue);
		return TRUE;
	}
	if ((what = get_text (mapping, "air")) != NULL)
	{
		cue.kind = CUE_AIR;
		cue.place[0] = 6.0f;
		if (!get_number (mapping, "kpa", &cue.number) || cue.number < 5.0 || cue.number > 1000.0)
			return complain (error, place, "kpa is the air the tires are to have, 5 to 1000");
		if (get_text (mapping, "rate") != NULL)
			cue.place[0] = (gfloat)g_ascii_strtod (get_text (mapping, "rate"), NULL);
		cue.entity = g_strdup (what);
		g_array_append_val (self->cues, cue);
		return TRUE;
	}
	if ((what = get_text (mapping, "ride")) != NULL)
	{
		cue.kind = CUE_RIDE;
		cue.entity = g_strdup (what);
		cue.value = g_strdup (get_text (mapping, "car"));
		cue.property = g_strdup (get_text (mapping, "seat"));
		cue.number = get_flag (mapping, "hurried") ? (gdouble)LCY_RIDE_HURRIES : cue.at <= 0.0 ? (gdouble)LCY_RIDE_AT_ONCE : (gdouble)LCY_RIDE_CALMLY;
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
	if (!has_only (mapping, "from kind of eye to fov looks glasses drift", place, error))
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
	if (yaml_mapping_has_member (mapping, "drift") && !get_point (mapping, "drift", camera.drift))
		return complain (error, place, "drift is three numbers, metres a second");
	if (!get_point (mapping, "eye", camera.eye) || !get_point (mapping, "to", camera.to))
		return complain (error, place, "eye and to are three numbers each");
	camera.fov = (gfloat)fov;
	camera.glasses = get_flag (mapping, "glasses");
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
	if (!has_only (mapping, "from until who says mood radio", place, error))
		return FALSE;
	line.mood = LCY_MOOD_CALM;
	if (get_text (mapping, "mood") != NULL)
	{
		const gchar *const moods[] = { "low", "calm", "tense", "shout" };
		guint              i;

		for (i = 0; i < G_N_ELEMENTS (moods) && g_strcmp0 (get_text (mapping, "mood"), moods[i]) != 0; i++)
			;
		if (i == G_N_ELEMENTS (moods))
			return complain (error, place, "mood is low, calm, tense or shout");
		line.mood = (LcyMood)i;
	}
	line.radio = get_flag (mapping, "radio");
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
	return list != NULL || complain (error, name, "cues, cameras, lines, people, containers, keypads, cards and gates are lists");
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
	if (!has_only (mapping, "level length cues cameras lines people containers keypads cards gates carries ears fade_in fade_out steady", name, error))
		return NULL;
	self->level = g_strdup (get_text (mapping, "level"));
	self->ears = g_strdup (get_text (mapping, "ears"));
	self->carries = g_strdup (get_text (mapping, "carries"));
	self->steady = get_flag (mapping, "steady");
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
	if (!get_number (mapping, "fade_in", &self->fades_in) || !get_number (mapping, "fade_out", &self->fades_out) || self->fades_in < 0.0 || self->fades_out < 0.0)
	{
		(void)complain (error, name, "fade_in and fade_out are seconds");
		return NULL;
	}
	if (!read_list (self, mapping, "cues", read_cue, name, error) || !read_list (self, mapping, "cameras", read_camera, name, error)
	    || !read_list (self, mapping, "lines", read_line, name, error) || !read_list (self, mapping, "people", read_role, name, error)
	    || !read_list (self, mapping, "containers", read_box, name, error) || !read_list (self, mapping, "keypads", read_lock, name, error)
	    || !read_list (self, mapping, "cards", read_card, name, error)
	    || !read_list (self, mapping, "gates", read_gate, name, error))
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

static LrgDoorComponent *
find_door(
	LcyStage    *stage,
	const gchar *name
){
	LrgEntity3D *entity = name != NULL ? lrg_world3d_find_by_name (lcy_stage_get_world (stage), name) : NULL;

	return entity != NULL ? (LrgDoorComponent *)lrg_entity3d_get_component (entity, LRG_TYPE_DOOR_COMPONENT) : NULL;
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

	if (cue->kind == CUE_PLAY)
		lcy_stage_play (stage, cue->entity, (LcyNoiseKind)(gint)cue->number, cue->place);
	if (cue->kind == CUE_STOP)
		lcy_stage_stop (stage, cue->entity);
	if (cue->kind == CUE_PLAY || cue->kind == CUE_STOP)
		return TRUE;
	if (cue->kind == CUE_OPEN || cue->kind == CUE_CLOSE)
	{
		LrgDoorComponent *door = find_door (stage, cue->entity);

		if (door == NULL)
		{
			g_set_error (error, LCY_CONFIG_ERROR, LCY_CONFIG_ERROR_KEY, "there is no door called %s", cue->entity);
			return FALSE;
		}
		if (cue->kind == CUE_OPEN)
			(void)lrg_door_component_open (door);
		else
			lrg_door_component_close (door);
		return TRUE;
	}
	if (cue->kind == CUE_TYPE)
	{
		if (lcy_stage_get_session (stage) == NULL || lcy_session_type (lcy_stage_get_session (stage), cue->entity, cue->property, cue->value))
			return TRUE;
		g_set_error (error, LCY_CONFIG_ERROR, LCY_CONFIG_ERROR_KEY, "%s cannot type on %s: one of them is not here", cue->entity, cue->property);
		return FALSE;
	}
	if (cue->kind == CUE_RIDE)
	{
		LcyActor *actor = lcy_stage_get_session (stage) != NULL ? lcy_session_get_actor (lcy_stage_get_session (stage), cue->entity) : NULL;

		entity = cue->value != NULL ? lrg_world3d_find_by_name (lcy_stage_get_world (stage), cue->value) : NULL;
		if (actor == NULL || (cue->value != NULL && entity == NULL))
		{
			g_set_error (error, LCY_CONFIG_ERROR, LCY_CONFIG_ERROR_KEY, "%s cannot ride in %s: one of them is not here", cue->entity, cue->value != NULL ? cue->value : "nothing");
			return FALSE;
		}
		lcy_actor_ride (actor, entity, cue->property, (LcyRideManner)(gint)cue->number);
		return TRUE;
	}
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

const gchar *
lcy_chapter_get_ears(
	LcyChapter *self
){
	g_return_val_if_fail (LCY_IS_CHAPTER (self), NULL);

	return self->ears;
}

gboolean
lcy_chapter_is_steady(
	LcyChapter *self
){
	g_return_val_if_fail (LCY_IS_CHAPTER (self), FALSE);

	return self->steady;
}

/* Somebody of that name, at any depth below. */
static LrgEntity3D *
find_below(
	LrgEntity3D *entity,
	const gchar *name
){
	guint i;

	for (i = 0; i < lrg_entity3d_get_n_children (entity); i++)
	{
		LrgEntity3D *child = lrg_entity3d_get_child (entity, i);
		LrgEntity3D *found = g_strcmp0 (lrg_entity3d_get_name (child), name) == 0 ? child : find_below (child, name);

		if (found != NULL)
			return found;
	}
	return NULL;
}

/* The dots and lamps of a keypad. */
static void
light_keypad(
	LcyStage    *stage,
	const gchar *name
){
	LcyKeypad   *lock = lcy_session_get_keypad (lcy_stage_get_session (stage), name);
	LrgEntity3D *pad = lrg_world3d_find_by_name (lcy_stage_get_world (stage), name);
	guint        i;

	if (pad == NULL || lock == NULL)
		return;
	for (i = 0; i < LCY_CODE_DIGITS + 2u; i++)
	{
		static const gchar *const names[] = { "dot1", "dot2", "dot3", "dot4", "red", "green" };
		LrgEntity3D              *dot = find_below (pad, names[i]);

		if (dot != NULL)
			lrg_entity3d_set_visible (dot, i < LCY_CODE_DIGITS ? i < lcy_keypad_get_n_typed (lock) : (i == LCY_CODE_DIGITS) != lcy_keypad_is_open (lock));
	}
}

/* What a chapter and its stage are to a session that has just felt a key. */
typedef struct
{
	LcyChapter *chapter;
	LcyStage   *stage;      /* not ours: it owns the session, which owns this */
} Listening;

static void
listening_free(
	gpointer  data,
	GClosure *closure
){
	(void)closure;
	g_object_unref (((Listening *)data)->chapter);
	g_free (data);
}

static void
on_key_pressed(
	LcySession  *session,
	const gchar *name,
	gint         answer,
	gpointer     user_data
){
	Listening   *listening = (Listening *)user_data;
	LcyStage    *stage = listening->stage;
	LrgEntity3D *pad = lrg_world3d_find_by_name (lcy_stage_get_world (stage), name);
	gfloat       at[3] = { 0.0f, 0.0f, 0.0f };
	guint        i;

	(void)session;
	if (pad != NULL)
		lrg_entity3d_get_world_position (pad, at);
	light_keypad (stage, name);
	lcy_stage_play (stage, name, answer == LCY_KEYPAD_OPEN ? LCY_NOISE_ACCEPTED : answer == LCY_KEYPAD_REFUSED ? LCY_NOISE_REFUSED : LCY_NOISE_BEEP, at);
	if (answer != LCY_KEYPAD_OPEN)
		return;
	for (i = 0; i < listening->chapter->locks->len; i++)
	{
		const Lock       *lock = &g_array_index (listening->chapter->locks, Lock, i);
		LrgDoorComponent *door;

		if (g_strcmp0 (lock->name, name) != 0)
			continue;
		if (lock->stops != NULL)
			lcy_stage_stop (stage, lock->stops);
		door = find_door (stage, lock->opens);
		if (door != NULL)
		{
			g_object_set (door, "locked", FALSE, NULL);
			(void)lrg_door_component_open (door);
		}
	}
}

/* A little more air in tires that hang on a compressor; drops those that are full. */
static void
fill_tires(
	LcyChapter *self,
	LcyStage   *stage,
	gdouble     delta
){
	guint i;
	guint k;

	for (i = self->airing->len; i-- > 0;)
	{
		const Airing    *airing = &g_array_index (self->airing, Airing, i);
		LrgEntity3D     *entity = lrg_world3d_find_by_name (lcy_stage_get_world (stage), airing->car);
		LrgComponent    *motor = entity != NULL ? lrg_entity3d_get_component (entity, LRG_TYPE_MOTOR_VEHICLE_COMPONENT) : NULL;
		LrgMotorVehicle *vehicle = motor != NULL ? lrg_motor_vehicle_component_get_vehicle (LRG_MOTOR_VEHICLE_COMPONENT (motor)) : NULL;
		gboolean         full = TRUE;

		for (k = 0; vehicle != NULL && k < 4; k++)
		{
			LrgTire      *tire = lrg_motor_vehicle_get_tire (vehicle, k / 2u, k % 2u);
			const gdouble now = lrg_tire_get_pressure (tire);

			if (now >= airing->to)
				continue;
			(void)lrg_tire_set_pressure (tire, MIN (now + airing->rate * delta, airing->to));
			full = FALSE;
		}
		if (full)
		{
			lcy_stage_stop (stage, "compressor");
			g_array_remove_index (self->airing, i);
		}
	}
}

static gboolean
is_for_player(
	LcyChapter *self,
	const Cue  *cue
);

/* Whether a cue says how things are at the beginning, and not what happens then. */
static gboolean
is_beginning(
	const Cue *cue
){
	return cue->at <= 0.0 && (cue->kind == CUE_TIRES || cue->kind == CUE_LAMPS || cue->kind == CUE_RIDE
	                          || (cue->kind == CUE_SET && g_strcmp0 (cue->component, "motor-driver3d") != 0));
}

/*
 * Before a chapter begins its cars come to rest on their tires, and whoever rides in them
 * sits there.  Nobody hears that or sees it, and nobody of the session thinks meanwhile.
 */
static gboolean
settle(
	LcyChapter  *self,
	LcyStage    *stage,
	GError     **error
){
	LrgWorld3D   *world = lcy_stage_get_world (stage);
	LrgEntity3D  *air = lrg_world3d_find_by_name (world, "Air");
	LrgComponent *sound = air != NULL ? lrg_entity3d_get_component (air, LRG_TYPE_AIR_SOUND_COMPONENT) : NULL;
	gboolean      good = TRUE;
	guint         i;

	if (sound != NULL)
		lrg_component_set_enabled (sound, FALSE);
	/* what cues do to tires and lamps is there after the first step */
	lrg_world3d_step (world, LCY_STEP);
	for (i = 0; i < self->cues->len && good; i++)
		if (is_beginning (&g_array_index (self->cues, Cue, i)) && !is_for_player (self, &g_array_index (self->cues, Cue, i)))
			good = do_cue (&g_array_index (self->cues, Cue, i), stage, error);
	for (i = 0; i < SETTLES && good; i++)
		lrg_world3d_step (world, LCY_STEP);
	if (sound != NULL)
		lrg_component_set_enabled (sound, TRUE);
	self->settled = TRUE;
	return good;
}

/* All that is said in it, while the level loads: nothing is read while it plays. */
void
lcy_chapter_load_voices(
	LcyChapter *self
){
	g_autofree gchar *data = NULL;
	guint             i;

	g_return_if_fail (LCY_IS_CHAPTER (self));

	data = lcy_data_folder ();

	for (i = 0; data != NULL && i < self->lines->len; i++)
	{
		Line             *line = &g_array_index (self->lines, Line, i);
		g_autofree gchar *path = NULL;

		if (line->who == NULL || line->voice != NULL)
			continue;
		path = lcy_voice_find_path (data, line->who, line->says);
		line->voice = lcy_voice_new_from_file (path);
		if (line->voice == NULL)
		{
			g_debug ("nobody has spoken %s", path);
			continue;
		}
		lcy_voice_set_radio (line->voice, line->radio);
		/* words stay as long as they are spoken */
		line->until = MAX (line->until, line->from + lcy_voice_get_length (line->voice) + 0.25);
	}
}

gboolean
lcy_chapter_populate(
	LcyChapter  *self,
	LcyStage    *stage,
	LcyRules    *rules,
	guint32      seed,
	GError     **error
){
	g_autoptr(LcySession) session = NULL;
	guint                 i;

	g_return_val_if_fail (LCY_IS_CHAPTER (self) && LCY_IS_STAGE (stage) && LCY_IS_RULES (rules), FALSE);

	lcy_chapter_load_voices (self);
	if (self->roles->len == 0)
		return settle (self, stage, error);
	session = lcy_session_new (lcy_stage_get_world (stage), rules, seed);
	for (i = 0; i < self->roles->len; i++)
	{
		const Role *role = &g_array_index (self->roles, Role, i);
		LcyActor   *actor;

		actor = lcy_session_add (session, role->name, role->faction, role->mind, role->awake, error);
		if (actor == NULL)
			return FALSE;
		lcy_actor_set_toughness (actor, (gfloat)role->tough);
		if (role->placed)
			lcy_actor_place (actor, role->at, (gfloat)(role->yaw * G_PI / 180.0));
		lcy_session_set_deaf (session, role->name, role->deaf);
	}
	if (self->carries != NULL && self->ears != NULL)
		lcy_loot_give_list (lcy_session_get_loot (session), self->ears, self->carries);
	for (i = 0; i < self->boxes->len; i++)
	{
		const Box     *box = &g_array_index (self->boxes, Box, i);
		g_auto(GStrv)  lots = NULL;
		guint          number;
		guint          k;

		number = lcy_loot_add_container (lcy_session_get_loot (session), box->title, box->at);
		lots = g_strsplit (box->holds, ",", -1);
		for (k = 0; lots[k] != NULL; k++)
		{
			gchar *count = strrchr (g_strstrip (lots[k]), ' ');

			*count = '\0';
			lcy_loot_put (lcy_session_get_loot (session), number, lots[k], (guint)g_ascii_strtoull (count + 1, NULL, 10));
		}
	}
	for (i = 0; i < self->locks->len; i++)
	{
		const Lock  *lock = &g_array_index (self->locks, Lock, i);
		LrgEntity3D *pad = lrg_world3d_find_by_name (lcy_stage_get_world (stage), lock->name);
		gfloat       at[3];
		gfloat       q[4];

		if (pad == NULL)
		{
			g_set_error (error, LCY_CONFIG_ERROR, LCY_CONFIG_ERROR_KEY, "there is no keypad called %s in the level", lock->name);
			return FALSE;
		}
		lrg_entity3d_get_world_position (pad, at);
		lrg_entity3d_get_world_rotation (pad, q);
		(void)lcy_session_add_keypad (session, lock->name, at, 2.0f * atan2f (q[1], q[3]), lock->code);
	}
	if (self->locks->len > 0)
	{
		Listening *listening;

		listening = g_new0 (Listening, 1);
		listening->chapter = (LcyChapter *)g_object_ref (self);
		listening->stage = stage;
		(void)g_signal_connect_data (session, "key-pressed", G_CALLBACK (on_key_pressed), listening, listening_free, (GConnectFlags)0);
	}
	lcy_stage_set_session (stage, session);
	return settle (self, stage, error);
}

void
lcy_chapter_take_over(
	LcyChapter  *self,
	const gchar *who,
	const gchar *car
){
	g_return_if_fail (LCY_IS_CHAPTER (self));

	g_free (self->player);
	self->player = g_strdup (who);
	g_free (self->players_car);
	self->players_car = g_strdup (car);
}

const gchar *
lcy_chapter_get_carried(
	LcyChapter *self
){
	g_return_val_if_fail (LCY_IS_CHAPTER (self), NULL);

	return self->carries;
}

void
lcy_chapter_fill_tires(
	LcyChapter  *self,
	const gchar *car,
	gdouble      kpa,
	gdouble      rate
){
	Airing airing;

	g_return_if_fail (LCY_IS_CHAPTER (self) && car != NULL && rate > 0.0);

	airing.car = g_strdup (car);
	airing.to = kpa;
	airing.rate = rate;
	g_array_append_val (self->airing, airing);
}

/* Whether a cue is about what a person decides now. */
static gboolean
is_for_player(
	LcyChapter *self,
	const Cue  *cue
){
	if (self->player != NULL && g_strcmp0 (cue->entity, self->player) == 0)
		return cue->kind == CUE_ORDER || cue->kind == CUE_TYPE || (cue->kind == CUE_RIDE && cue->at > 0.0);
	return self->players_car != NULL && g_strcmp0 (cue->entity, self->players_car) == 0
	       && (cue->kind == CUE_AIR || (cue->kind == CUE_SET && g_strcmp0 (cue->component, "motor-driver3d") == 0));
}

/* Whether what a gate waits for has been done. */
static gboolean
is_through(
	LcyChapter *self,
	LcyStage   *stage,
	const Gate *gate
){
	LcySession  *session = lcy_stage_get_session (stage);
	LcyActor    *actor = session != NULL && self->player != NULL ? lcy_session_get_actor (session, self->player) : NULL;
	LrgEntity3D *car;
	gfloat       at[3];
	guint        i;

	switch (gate->kind)
	{
	case GATE_NEAR:
		car = actor != NULL ? lcy_actor_get_car (actor) : lrg_world3d_find_by_name (lcy_stage_get_world (stage), self->players_car);
		if (car != NULL)
			lrg_entity3d_get_world_position (car, at);
		else if (actor != NULL)
			lcy_actor_get_position (actor, at);
		else
			return TRUE;
		return hypotf (at[0] - gate->place[0], at[2] - gate->place[2]) < (gfloat)gate->reach && fabsf (at[1] - gate->place[1]) < 2.2f;
	case GATE_OUT:
		return actor == NULL || lcy_actor_get_car (actor) == NULL;
	case GATE_IN:
		return actor == NULL || lcy_actor_get_car (actor) != NULL;
	case GATE_HAS:
		return actor == NULL || lcy_loot_count (lcy_session_get_loot (session), self->player, gate->name) > 0;
	case GATE_OPEN:
		return session == NULL || lcy_session_get_keypad (session, gate->name) == NULL || lcy_keypad_is_open (lcy_session_get_keypad (session, gate->name));
	case GATE_CLEAR:
		for (i = 0; session != NULL && i < lcy_session_get_n_actors (session); i++)
			if (g_strcmp0 (lcy_actor_get_side (lcy_session_get_nth (session, i))->faction, gate->name) == 0
			    && lcy_session_is_awake (session, i) && !lcy_actor_is_down (lcy_session_get_nth (session, i)))
				return FALSE;
		return TRUE;
	case GATE_FULL:
	default:
		car = lrg_world3d_find_by_name (lcy_stage_get_world (stage), gate->name);
		if (car != NULL)
		{
			LrgComponent *motor = lrg_entity3d_get_component (car, LRG_TYPE_MOTOR_VEHICLE_COMPONENT);

			if (motor != NULL && lrg_motor_vehicle_component_get_vehicle (LRG_MOTOR_VEHICLE_COMPONENT (motor)) != NULL)
				return lrg_tire_get_pressure (lrg_motor_vehicle_get_tire (lrg_motor_vehicle_component_get_vehicle (LRG_MOTOR_VEHICLE_COMPONENT (motor)), 0, 0)) > 200.0;
		}
		return TRUE;
	}
}

const gchar *
lcy_chapter_get_gate(
	LcyChapter *self,
	LcyStage   *stage,
	gdouble     time
){
	guint i;

	g_return_val_if_fail (LCY_IS_CHAPTER (self) && LCY_IS_STAGE (stage), NULL);

	/* the clock stands right before the moment a gate is for */
	for (i = 0; i < self->gates->len; i++)
	{
		const Gate *gate = &g_array_index (self->gates, Gate, i);

		if (time < gate->at && time + 1.5 / 60.0 >= gate->at && !is_through (self, stage, gate))
			return gate->hint;
	}
	return NULL;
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
		if (cue->at < from || cue->at >= to || is_for_player (self, cue) || (self->settled && is_beginning (cue)))
			continue;
		if (cue->kind == CUE_AIR)
		{
			Airing airing;

			airing.car = g_strdup (cue->entity);
			airing.to = cue->number;
			airing.rate = (gdouble)cue->place[0];
			g_array_append_val (self->airing, airing);
		}
		else if (!do_cue (cue, stage, error))
			return FALSE;
	}
	for (i = 0; i < self->lines->len; i++)
	{
		const Line *line = &g_array_index (self->lines, Line, i);

		if (line->from >= from && line->from < to && line->who != NULL)
			lcy_stage_say (stage, line->who, line->says, line->voice, line->mood, line->radio,
			               line->voice != NULL ? lcy_voice_get_length (line->voice) : line->until - line->from);
	}
	fill_tires (self, stage, to > from ? to - from : 1.0 / 60.0);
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

/*
 * A camera behind somebody comes nearer when a wall or a car is between them, at once, and
 * goes back slowly.  How much of its way is left is what @self->near remembers.
 */
static void
keep_in_sight(
	LcyChapter   *self,
	LcyStage     *stage,
	LrgEntity3D  *entity,
	const gfloat *m,
	gboolean      cut,
	gdouble       delta,
	gfloat       *eye
){
	LrgDynamicsWorld *physics = lrg_world3d_get_physics (lcy_stage_get_world (stage));
	gfloat            from[3] = { m[12], m[13] + 1.55f, m[14] };
	gfloat            way[3];
	gfloat            part = 1.0f;
	LrgRayHit         hit;
	guint             k;

	/* a car fills its own picture, and nothing stands that near to it */
	if (physics == NULL || lrg_entity3d_get_component (entity, LRG_TYPE_PERSON_COMPONENT) == NULL)
		return;
	for (k = 0; k < 3; k++)
		way[k] = eye[k] - from[k];
	if (lrg_dynamics_world_raycast (physics, from, way, 1.18f, LRG_PHYSICS_LAYERS_ALL, LRG_PHYSICS_NO_BODY, &hit))
		part = CLAMP (hit.fraction - 0.18f, 0.25f, 1.0f);
	self->near = cut || part < self->near ? part : self->near + (part - self->near) * ease (delta, 0.5);
	for (k = 0; k < 3; k++)
		eye[k] = from[k] + self->near * way[k];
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
		/* somebody holds it: it is never quite still, and least of all with a long lens */
		const gfloat t = (gfloat)time;

		for (k = 0; k < 3; k++)
			eye[k] = camera->eye[k] + camera->drift[k] * (gfloat)(time - camera->from)
			         + 0.0045f * (sinf (0.83f * t + 1.7f * (gfloat)k) + 0.6f * sinf (1.97f * t + 2.9f * (gfloat)k));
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
	if (camera->kind == CAMERA_CHASE && entity != NULL)
		keep_in_sight (self, stage, entity, m, cut, delta, eye);
	memcpy (view->eye, eye, sizeof eye);
	memcpy (view->target, target, sizeof target);
	view->fov = camera->fov;
	view->cut = cut;
}

gboolean
lcy_chapter_is_through_glasses(
	LcyChapter *self,
	gdouble     time
){
	gboolean glasses = FALSE;
	guint    i;

	g_return_val_if_fail (LCY_IS_CHAPTER (self), FALSE);

	for (i = 0; i < self->cameras->len && g_array_index (self->cameras, Camera, i).from <= time; i++)
		glasses = g_array_index (self->cameras, Camera, i).glasses;
	return glasses;
}

static gfloat
smooth(
	gfloat x
){
	return x * x * (3.0f - 2.0f * x);
}

const gchar *
lcy_chapter_get_card(
	LcyChapter   *self,
	gdouble       time,
	const gchar **below,
	gfloat       *shows
){
	guint i;

	g_return_val_if_fail (LCY_IS_CHAPTER (self), NULL);

	for (i = 0; i < self->cards->len; i++)
	{
		const Card *card = &g_array_index (self->cards, Card, i);

		if (time < card->from || time >= card->until)
			continue;
		*below = card->below;
		*shows = smooth ((gfloat)MIN (MIN (time - card->from, card->until - time) / 0.9, 1.0));
		return card->title;
	}
	return NULL;
}

gfloat
lcy_chapter_get_darkness(
	LcyChapter *self,
	gdouble     time
){
	gdouble light;

	g_return_val_if_fail (LCY_IS_CHAPTER (self), 0.0f);

	light = 1.0;
	if (self->fades_in > 0.0)
		light = MIN (light, time / self->fades_in);
	if (self->fades_out > 0.0)
		light = MIN (light, (self->length - time) / self->fades_out);
	return 1.0f - smooth ((gfloat)CLAMP (light, 0.0, 1.0));
}

gboolean
lcy_chapter_check_voices(
	LcyChapter  *self,
	GError     **error
){
	guint i;
	guint k;

	g_return_val_if_fail (LCY_IS_CHAPTER (self), FALSE);

	for (i = 0; i < self->lines->len; i++)
	{
		const Line *line = &g_array_index (self->lines, Line, i);

		if (line->who != NULL && line->voice == NULL)
		{
			g_set_error (error, LCY_CONFIG_ERROR, LCY_CONFIG_ERROR_VALUE, "nobody has spoken \"%s\" for %s yet: make voices", line->says, line->who);
			return FALSE;
		}
		for (k = 0; k < i; k++)
		{
			const Line *other = &g_array_index (self->lines, Line, k);

			if (line->from < other->until && other->from < line->until)
			{
				g_set_error (error, LCY_CONFIG_ERROR, LCY_CONFIG_ERROR_VALUE, "\"%s\" and \"%s\" are said at the same time", other->says, line->says);
				return FALSE;
			}
		}
	}
	return TRUE;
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
