/* lcy-hud.c - what is drawn over the picture
 *
 * Copyright 2027 Zach Podbielniak
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "lcy-hud.h"

#include <math.h>
#include <raylib.h>
#include <rlgl.h>
#include <yaml-glib.h>

typedef struct
{
	gchar *title;
	gchar *about;
	Color  color;
} Item;

struct _LcyHud
{
	GObject     parent_instance;

	Font        font;
	gboolean    has_font;
	GHashTable *items;
};

G_DEFINE_FINAL_TYPE (LcyHud, lcy_hud, G_TYPE_OBJECT)

static void
item_free(
	gpointer data
){
	g_free (((Item *)data)->title);
	g_free (((Item *)data)->about);
	g_free (data);
}

static void
lcy_hud_finalize(
	GObject *object
){
	LcyHud *self = LCY_HUD (object);

	if (self->has_font && IsWindowReady ())
		UnloadFont (self->font);
	g_hash_table_unref (self->items);
	G_OBJECT_CLASS (lcy_hud_parent_class)->finalize (object);
}

static void
lcy_hud_class_init(
	LcyHudClass *klass
){
	G_OBJECT_CLASS (klass)->finalize = lcy_hud_finalize;
}

static void
lcy_hud_init(
	LcyHud *self
){
	self->items = g_hash_table_new_full (g_str_hash, g_str_equal, g_free, item_free);
}

static const gchar *
get_text(
	YamlMapping *mapping,
	const gchar *key
){
	YamlNode *node = yaml_mapping_get_member (mapping, key);

	return node != NULL && yaml_node_get_node_type (node) == YAML_NODE_SCALAR ? yaml_node_get_scalar (node) : NULL;
}

LcyHud *
lcy_hud_new(
	const gchar  *data,
	gint          height,
	GError      **error
){
	static const gchar *const fonts[] = { "/usr/share/fonts/dejavu-sans-fonts/DejaVuSansCondensed.ttf", "/usr/share/fonts/dejavu-sans-fonts/DejaVuSans.ttf" };
	g_autoptr(LcyHud)     self = NULL;
	g_autoptr(YamlParser) parser = NULL;
	g_autofree gchar     *path = NULL;
	YamlNode             *root;
	YamlMapping          *all;
	guint                 i;

	self = (LcyHud *)g_object_new (LCY_TYPE_HUD, NULL);
	path = g_build_filename (data, "items", "items.yaml", NULL);
	parser = yaml_parser_new ();
	if (!yaml_parser_load_from_file (parser, path, error))
		return NULL;
	root = yaml_parser_get_root (parser);
	all = root != NULL && yaml_node_get_node_type (root) == YAML_NODE_MAPPING ? yaml_node_get_mapping (root) : NULL;
	for (i = 0; all != NULL && i < yaml_mapping_get_size (all); i++)
	{
		const gchar *name = yaml_mapping_get_key (all, i);
		YamlNode    *node = yaml_mapping_get_member (all, name);
		YamlMapping *one = yaml_node_get_node_type (node) == YAML_NODE_MAPPING ? yaml_node_get_mapping (node) : NULL;
		const gchar *color = one != NULL ? get_text (one, "color") : NULL;
		guint64      rgb = color != NULL && color[0] == '#' ? g_ascii_strtoull (color + 1, NULL, 16) : 0x808080;
		Item        *item;

		if (one == NULL || get_text (one, "title") == NULL)
		{
			g_set_error (error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, "%s: %s has no title", path, name);
			return NULL;
		}
		item = g_new0 (Item, 1);
		item->title = g_strdup (get_text (one, "title"));
		item->about = g_strdup (get_text (one, "about"));
		item->color = (Color) { (guchar)(rgb >> 16), (guchar)(rgb >> 8), (guchar)rgb, 255 };
		g_hash_table_replace (self->items, g_strdup (name), item);
	}
	self->font = GetFontDefault ();
	for (i = 0; i < G_N_ELEMENTS (fonts) && !self->has_font; i++)
		if (g_file_test (fonts[i], G_FILE_TEST_EXISTS))
		{
			self->font = LoadFontEx (fonts[i], MAX (height / 16, 24), NULL, 0);
			GenTextureMipmaps (&self->font.texture);
			SetTextureFilter (self->font.texture, TEXTURE_FILTER_TRILINEAR);
			self->has_font = TRUE;
		}
	return (LcyHud *)g_steal_pointer (&self);
}

static void
write_text(
	LcyHud      *self,
	const gchar *text,
	gfloat       x,
	gfloat       y,
	gfloat       size,
	Color        color
){
	const gfloat off = MAX (size * 0.055f, 1.0f);

	DrawTextEx (self->font, text, (Vector2) { x + off, y + off }, size, 0.0f, (Color) { 0, 0, 0, (guchar)(color.a * 4 / 5) });
	DrawTextEx (self->font, text, (Vector2) { x, y }, size, 0.0f, color);
}

static void
write_middle(
	LcyHud      *self,
	const gchar *text,
	gfloat       y,
	gfloat       size,
	gint         width,
	Color        color
){
	const Vector2 long_ = MeasureTextEx (self->font, text, size, 0.0f);

	write_text (self, text, 0.5f * ((gfloat)width - long_.x), y, size, color);
}

void
lcy_hud_draw_subtitle(
	LcyHud      *self,
	const gchar *who,
	const gchar *text,
	gint         width,
	gint         height
){
	g_autofree gchar *line = NULL;

	g_return_if_fail (LCY_IS_HUD (self));

	line = who != NULL ? g_strdup_printf ("%s:  %s", who, text) : g_strdup (text);
	write_middle (self, line, (gfloat)height * 0.90f, (gfloat)height * 0.034f, width, (Color) { 236, 236, 230, 255 });
}

void
lcy_hud_draw_hint(
	LcyHud      *self,
	const gchar *text,
	gint         width,
	gint         height
){
	g_return_if_fail (LCY_IS_HUD (self));

	write_middle (self, text, (gfloat)height * 0.955f, (gfloat)height * 0.024f, width, (Color) { 200, 204, 200, 220 });
}

void
lcy_hud_draw_loot(
	LcyHud  *self,
	LcyLoot *loot,
	guint    container,
	gint     width,
	gint     height
){
	const gfloat unit = (gfloat)height / 720.0f;
	const gfloat wide = 292.0f * unit;
	const gfloat tall = 50.0f * unit;
	const gfloat x = (gfloat)width - wide - 46.0f * unit;
	gfloat       y = 170.0f * unit;
	guint        n;
	guint        i;

	g_return_if_fail (LCY_IS_HUD (self) && LCY_IS_LOOT (loot));

	n = lcy_loot_get_n_items (loot, container);
	DrawRectangleRec ((Rectangle) { x - 12.0f * unit, y - 46.0f * unit, wide + 24.0f * unit, 58.0f * unit + (gfloat)n * (tall + 7.0f * unit) }, (Color) { 12, 14, 13, 178 });
	DrawRectangleRec ((Rectangle) { x - 12.0f * unit, y - 46.0f * unit, 3.0f * unit, 58.0f * unit + (gfloat)n * (tall + 7.0f * unit) }, (Color) { 196, 176, 112, 255 });
	write_text (self, lcy_loot_get_title (loot, container), x, y - 38.0f * unit, 24.0f * unit, (Color) { 226, 220, 196, 255 });
	for (i = 0; i < n; i++)
	{
		guint            count = 0;
		gboolean         taken = FALSE;
		const gchar     *name = lcy_loot_get_item (loot, container, i, &count, &taken);
		const Item      *item = (const Item *)g_hash_table_lookup (self->items, name);
		const Color      tint = item != NULL ? item->color : (Color) { 110, 110, 110, 255 };
		const guchar     shows = taken ? 110 : 255;
		g_autofree gchar *many = NULL;

		DrawRectangleRec ((Rectangle) { x, y, wide, tall }, (Color) { 34, 37, 35, (guchar)(taken ? 120 : 215) });
		DrawRectangleRec ((Rectangle) { x + 5.0f * unit, y + 5.0f * unit, tall - 10.0f * unit, tall - 10.0f * unit }, (Color) { tint.r, tint.g, tint.b, shows });
		DrawRectangleLinesEx ((Rectangle) { x + 5.0f * unit, y + 5.0f * unit, tall - 10.0f * unit, tall - 10.0f * unit }, MAX (1.5f * unit, 1.0f), (Color) { 220, 214, 196, (guchar)(shows / 3) });
		write_text (self, item != NULL ? item->title : name, x + tall + 4.0f * unit, y + 5.0f * unit, 20.0f * unit, (Color) { 232, 230, 220, shows });
		if (item != NULL && item->about != NULL)
			write_text (self, item->about, x + tall + 4.0f * unit, y + 28.0f * unit, 14.0f * unit, (Color) { 176, 176, 164, shows });
		many = taken ? g_strdup ("taken") : count > 1 ? g_strdup_printf ("x %u", count) : g_strdup ("");
		write_text (self, many, x + wide - MeasureTextEx (self->font, many, 16.0f * unit, 0.0f).x - 8.0f * unit, y + 7.0f * unit, 16.0f * unit, (Color) { 206, 188, 128, shows });
		y += tall + 7.0f * unit;
	}
}

void
lcy_hud_draw_card(
	LcyHud      *self,
	const gchar *title,
	const gchar *below,
	gfloat       shows,
	gint         width,
	gint         height
){
	const guchar alpha = (guchar)(255.0f * CLAMP (shows, 0.0f, 1.0f));

	g_return_if_fail (LCY_IS_HUD (self));

	write_middle (self, title, (gfloat)height * 0.40f, (gfloat)height * 0.115f, width, (Color) { 232, 228, 214, alpha });
	if (below != NULL)
		write_middle (self, below, (gfloat)height * 0.545f, (gfloat)height * 0.033f, width, (Color) { 186, 180, 160, alpha });
}

void
lcy_hud_draw_binoculars(
	LcyHud *self,
	gint    width,
	gint    height
){
	const gfloat radius = 0.47f * (gfloat)height;
	const gfloat apart = 0.36f * (gfloat)height;
	gint         y;

	g_return_if_fail (LCY_IS_HUD (self));

	/* line by line: what lies outside of both circles, with a soft rim */
	for (y = 0; y < height; y += 2)
	{
		const gfloat off = (gfloat)y - 0.5f * (gfloat)height;
		guint        rim;

		for (rim = 0; rim < 5; rim++)
		{
			const gfloat r = radius * (1.0f - 0.012f * (gfloat)rim);
			const gfloat half = fabsf (off) < r ? sqrtf (r * r - off * off) + apart : 0.0f;
			const gfloat left = 0.5f * (gfloat)width - half;
			const Color  dark = { 2, 3, 3, (guchar)(rim == 0 ? 250 : 70) };

			DrawRectangleRec ((Rectangle) { 0.0f, (gfloat)y, half > 0.0f ? left : (gfloat)width, 2.0f }, dark);
			if (half > 0.0f)
				DrawRectangleRec ((Rectangle) { 0.5f * (gfloat)width + half, (gfloat)y, left, 2.0f }, dark);
			/* and the notch between them */
			if (half > 0.0f && sqrtf (MAX (r * r - off * off, 0.0f)) < apart)
			{
				const gfloat gap = apart - sqrtf (r * r - off * off);

				DrawRectangleRec ((Rectangle) { 0.5f * (gfloat)width - gap, (gfloat)y, 2.0f * gap, 2.0f }, dark);
			}
		}
	}
}

void
lcy_hud_draw_hurt(
	LcyHud *self,
	gfloat  health,
	gfloat  dull,
	gint    width,
	gint    height
){
	const gfloat hurt = CLAMP (1.0f - health / 100.0f, 0.0f, 1.0f);
	const gint   rim = height / 4;
	const Color  none = { 30, 0, 0, 0 };
	const Color  red = { (guchar)(70.0f * hurt), 0, 0, (guchar)(190.0f * hurt + 90.0f * CLAMP (dull, 0.0f, 1.0f)) };

	g_return_if_fail (LCY_IS_HUD (self));

	if (red.a < 4)
		return;
	DrawRectangleGradientV (0, 0, width, rim, red, none);
	DrawRectangleGradientV (0, height - rim, width, rim, none, red);
	DrawRectangleGradientH (0, 0, rim, height, red, none);
	DrawRectangleGradientH (width - rim, 0, rim, height, none, red);
}
