/* obj-to-rmesh.c - packs a mesh that tools/make-people.py writes to its standard input
 *
 * Copyright 2027 Zach Podbielniak
 * SPDX-License-Identifier: AGPL-3.0-or-later
 *
 * "VERTICES TRIANGLES", then "x y z nx ny nz u v" for each vertex and "a b c" for each
 * triangle.
 */

#include <libregnum.h>
#include <stdio.h>

int
main(
	int    argc,
	char **argv
){
	g_autoptr(LrgMeshData) mesh = NULL;
	g_autoptr(GError)      error = NULL;
	g_autofree gfloat     *at = NULL;
	g_autofree gfloat     *normal = NULL;
	g_autofree gfloat     *uv = NULL;
	g_autofree guint32    *corner = NULL;
	guint                  n;
	guint                  m;
	guint                  i;

	if (argc != 2 || g_str_equal (argv[1], "--help") || g_str_equal (argv[1], "-h"))
	{
		g_print ("usage: obj-to-rmesh OUT.rmesh < mesh.txt\nexample: tools/make-people.py runs it\nlicense: AGPL-3.0-or-later\n");
		return argc == 2 ? 0 : 2;
	}
	if (scanf ("%u %u", &n, &m) != 2 || n == 0 || m == 0 || n > 4000000u || m > 8000000u)
	{
		g_printerr ("no mesh\n");
		return 1;
	}
	at = g_new (gfloat, 3 * n);
	normal = g_new (gfloat, 3 * n);
	uv = g_new (gfloat, 2 * n);
	corner = g_new (guint32, 3 * m);
	for (i = 0; i < n; i++)
	{
		gfloat v;

		if (scanf ("%f %f %f %f %f %f %f %f", &at[3 * i], &at[3 * i + 1], &at[3 * i + 2], &normal[3 * i], &normal[3 * i + 1], &normal[3 * i + 2], &uv[2 * i], &v) != 8)
		{
			g_printerr ("vertex %u is missing\n", i);
			return 1;
		}
		/* pictures begin at the top here */
		uv[2 * i + 1] = 1.0f - v;
	}
	for (i = 0; i < m; i++)
		if (scanf ("%u %u %u", &corner[3 * i], &corner[3 * i + 1], &corner[3 * i + 2]) != 3 || MAX (MAX (corner[3 * i], corner[3 * i + 1]), corner[3 * i + 2]) >= n)
		{
			g_printerr ("triangle %u is missing\n", i);
			return 1;
		}
	mesh = lrg_mesh_data_new_from_triangles (at, 3u * (gsize)n, corner, 3u * (gsize)m, &error);
	if (mesh == NULL)
	{
		g_printerr ("%s\n", error->message);
		return 1;
	}
	if (!lrg_mesh_data_set_normals (mesh, normal, 3u * (gsize)n) || !lrg_mesh_data_set_uvs (mesh, uv, 2u * (gsize)n))
	{
		g_printerr ("its normals do not fit\n");
		return 1;
	}
	if (!lrg_mesh_data_save_to_file (mesh, argv[1], &error))
	{
		g_printerr ("%s\n", error->message);
		return 1;
	}
	return 0;
}
