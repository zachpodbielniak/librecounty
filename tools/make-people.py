#!/usr/bin/env python3
"""make-people.py - bodies, faces and clothes of the people of the game

Copyright 2027 Zach Podbielniak
SPDX-License-Identifier: AGPL-3.0-or-later

Shapes come from the MakeHuman project: its base mesh, morphs, clothes and textures, all of
them released as CC0 1.0 (docs/systems/people.org has where to get them).  This takes that
mesh, gives it age, build and a face, and poses it like the rig of libregnum
(person.rig.yaml), so that every motion, gun and wound of the engine goes on working.  What
comes out is in data/people/bodies/, and that is all the game needs.

  tools/make-people.py SOURCE               everybody
  tools/make-people.py SOURCE survivor ...  some of them

SOURCE is a folder with data/ of MakeHuman and its system assets below it.  Needs numpy,
Pillow and build/release/tools/obj-to-rmesh (make tools).
"""

import json
import re
import subprocess
import sys
from pathlib import Path

import numpy as np

ROOT: Path = Path(__file__).resolve().parent.parent
OUT: Path = ROOT / 'data' / 'people' / 'bodies'
RIG: Path = ROOT / 'deps' / 'libregnum' / 'examples' / 'data' / 'photoreal-game' / 'people' / 'person.rig.yaml'
PACKER: Path = ROOT / 'build' / 'release' / 'tools' / 'obj-to-rmesh'

# which bones of MakeHuman move with which of the engine
GROUPS: dict = {
	'hips': ['root', 'pelvis.L', 'pelvis.R', 'spine05'],
	'spine': ['spine04', 'spine03'],
	'chest': ['spine02', 'spine01', 'breast.L', 'breast.R'],
	'neck': ['neck01', 'neck02', 'neck03'],
}
for side in 'LR':
	GROUPS[f'clavicle.{side}'] = [f'clavicle.{side}', f'shoulder01.{side}']
	GROUPS[f'upper_arm.{side}'] = [f'upperarm01.{side}', f'upperarm02.{side}']
	GROUPS[f'lower_arm.{side}'] = [f'lowerarm01.{side}', f'lowerarm02.{side}']
	GROUPS[f'hand.{side}'] = [f'wrist.{side}'] + [f'metacarpal{i}.{side}' for i in range(1, 5)]
	GROUPS[f'upper_leg.{side}'] = [f'upperleg01.{side}', f'upperleg02.{side}']
	GROUPS[f'lower_leg.{side}'] = [f'lowerleg01.{side}', f'lowerleg02.{side}']
	GROUPS[f'foot.{side}'] = [f'foot.{side}']
	GROUPS[f'toes.{side}'] = [f'toe{i}-{k}.{side}' for i in range(1, 6) for k in range(1, 4)]
	for i, finger in enumerate(('thumb', 'index', 'middle', 'ring', 'pinky'), 1):
		for k in range(1, 4):
			GROUPS[f'{finger}{k}.{side}'] = [f'finger{i}-{k}.{side}']
NAMES: list = list(GROUPS) + ['head']


def to_engine(p: np.ndarray) -> np.ndarray:
	"""Decimetres that look along +Z become metres that look along +X."""
	return np.stack([p[..., 2], p[..., 1], -p[..., 0]], axis=-1) * 0.1


class Source(object):
	"""What MakeHuman has: a mesh whose vertices everything else refers to by number."""

	def __init__(self, folder: Path):
		self.folder: Path = folder
		base: Path = self.find('base.obj')
		self.v, self.vt, self.groups = read_obj(base)
		self.skeleton: dict = json.loads(self.find('default.mhskel').read_text())
		weights: dict = json.loads(self.find('default_weights.mhw').read_text())['weights']
		owner: dict = {bone: i for i, name in enumerate(NAMES) for bone in GROUPS.get(name, [])}
		self.w: np.ndarray = np.zeros((len(self.v), len(NAMES)))
		for bone, pairs in weights.items():
			k: int = owner.get(bone, len(NAMES) - 1)
			for index, value in pairs:
				self.w[index, k] += value
		self.w /= np.maximum(self.w.sum(axis=1, keepdims=True), 1e-9)

	def find(self, name: str) -> Path:
		found: list = sorted(self.folder.rglob(name))
		if not found:
			raise SystemExit(f'make-people.py: there is no {name} below {self.folder}')
		return found[0]

	def morph(self, name: str) -> tuple:
		lines: list = [x.split() for x in self.find(name + '.target').read_text().splitlines() if x.strip() and not x.startswith('#')]
		rows: np.ndarray = np.array([[float(y) for y in x[:4]] for x in lines]).reshape(-1, 4)
		return rows[:, 0].astype(int), rows[:, 1:4]


def read_obj(path: Path) -> tuple:
	"""Vertices, texture coordinates, and faces as [(v, vt), ...] for each group."""
	v: list = []
	vt: list = []
	groups: dict = {}
	now: str = ''
	for line in path.read_text().splitlines():
		parts: list = line.split()
		if not parts:
			continue
		if parts[0] == 'v':
			v.append([float(x) for x in parts[1:4]])
		elif parts[0] == 'vt':
			vt.append([float(x) for x in parts[1:3]])
		elif parts[0] == 'g':
			now = parts[1] if len(parts) > 1 else ''
		elif parts[0] == 'f':
			corners: list = [p.split('/') for p in parts[1:]]
			groups.setdefault(now, []).append([(int(c[0]) - 1, int(c[1]) - 1 if len(c) > 1 and c[1] else 0) for c in corners])
	return np.array(v), np.array(vt) if vt else np.zeros((1, 2)), groups


def read_rig() -> dict:
	"""Where the bones of the engine begin and end."""
	bones: dict = {}
	for m in re.finditer(r'\{name: ([\w.]+),.*?at: \[([^\]]*)\](?:, to: \[([^\]]*)\])?', RIG.read_text()):
		at: np.ndarray = np.array([float(x) for x in m.group(2).split(',')])
		to: np.ndarray = np.array([float(x) for x in m.group(3).split(',')]) if m.group(3) else at
		if m.group(1) in bones:
			continue
		bones[m.group(1)] = (at, to)
		if m.group(1).endswith('.L'):
			flip: np.ndarray = np.array([1.0, 1.0, -1.0])
			bones[m.group(1)[:-2] + '.R'] = (at * flip, to * flip)
	return bones


def turn_between(a: np.ndarray, b: np.ndarray) -> np.ndarray:
	"""The smallest turn from one direction to another."""
	a = a / np.linalg.norm(a)
	b = b / np.linalg.norm(b)
	v: np.ndarray = np.cross(a, b)
	c: float = float(a @ b)
	k: np.ndarray = np.array([[0, -v[2], v[1]], [v[2], 0, -v[0]], [-v[1], v[0], 0]])
	return np.eye(3) + k + k @ k / (1.0 + c)


class Body(object):
	"""Somebody: the base mesh with their morphs, and the way from it to the rig."""

	def __init__(self, source: Source, spec: dict, rig: dict):
		self.source: Source = source
		self.v: np.ndarray = source.v.copy()
		for name, amount in self.list_morphs(spec):
			index, offset = source.morph(name)
			self.v[index] += amount * offset
		self.at: np.ndarray = to_engine(self.v)
		self.fit(rig)

	@staticmethod
	def list_morphs(spec: dict) -> list:
		"""The mixture of MakeHuman's own corner shapes, and single features on top."""
		man: float = spec.get('man', 1.0)
		old: float = spec.get('old', 0.0)
		races: dict = spec.get('race', {'caucasian': 1.0})
		levels = lambda x: {'min': max(1 - 2 * x, 0), 'average': 1 - abs(2 * x - 1), 'max': max(2 * x - 1, 0)}
		out: list = []
		for gender, g in (('male', man), ('female', 1 - man)):
			for age, a in (('young', 1 - old), ('old', old)):
				for race, r in races.items():
					out.append((f'{race}-{gender}-{age}', g * a * r))
				for muscle, m in levels(spec.get('muscle', 0.6)).items():
					for weight, w in levels(spec.get('weight', 0.5)).items():
						out.append((f'universal-{gender}-{age}-{muscle}muscle-{weight}weight', g * a * m * w))
		for name, amount in spec.get('face', {}).items():
			both: list = [name] if not name.startswith('*') else [f'l{name[1:]}', f'r{name[1:]}']
			out += [(each, amount) for each in both]
		return [(name, amount) for name, amount in out if amount > 1e-4]

	def joint(self, bone: str, end: str) -> np.ndarray:
		index: list = self.source.skeleton['joints'][self.source.skeleton['bones'][bone][end]]
		return self.at[index].mean(axis=0)

	def fit(self, rig: dict) -> None:
		"""For each bone of the rig: how its part of the mesh gets there."""
		joint = self.joint
		ends: dict = {
			'hips': (joint('spine05', 'head'), joint('spine04', 'head')), 'spine': (joint('spine04', 'head'), joint('spine02', 'head')),
			'chest': (joint('spine02', 'head'), joint('neck01', 'head')), 'neck': (joint('neck01', 'head'), joint('head', 'head')),
		}
		goals: dict = {'hips': (rig['hips'][0] + [0, 0.02, 0], rig['spine'][0]), 'spine': (rig['spine'][0], rig['chest'][0]),
		               'chest': (rig['chest'][0], rig['neck'][0]), 'neck': (rig['neck'][0], rig['head'][0])}
		for s in 'LR':
			ends[f'clavicle.{s}'] = (joint(f'clavicle.{s}', 'head'), joint(f'upperarm01.{s}', 'head'))
			goals[f'clavicle.{s}'] = (rig[f'clavicle.{s}'][0], rig[f'upper_arm.{s}'][0])
			ends[f'upper_arm.{s}'] = (joint(f'upperarm01.{s}', 'head'), joint(f'lowerarm01.{s}', 'head'))
			goals[f'upper_arm.{s}'] = (rig[f'upper_arm.{s}'][0], rig[f'lower_arm.{s}'][0])
			ends[f'lower_arm.{s}'] = (joint(f'lowerarm01.{s}', 'head'), joint(f'wrist.{s}', 'head'))
			goals[f'lower_arm.{s}'] = (rig[f'lower_arm.{s}'][0], rig[f'hand.{s}'][0])
			ends[f'hand.{s}'] = (joint(f'wrist.{s}', 'head'), joint(f'finger3-1.{s}', 'head'))
			goals[f'hand.{s}'] = (rig[f'hand.{s}'][0], rig[f'middle1.{s}'][0])
			ends[f'upper_leg.{s}'] = (joint(f'upperleg01.{s}', 'head'), joint(f'lowerleg01.{s}', 'head'))
			goals[f'upper_leg.{s}'] = (rig[f'upper_leg.{s}'][0], rig[f'lower_leg.{s}'][0])
			ends[f'lower_leg.{s}'] = (joint(f'lowerleg01.{s}', 'head'), joint(f'foot.{s}', 'head'))
			goals[f'lower_leg.{s}'] = (rig[f'lower_leg.{s}'][0], rig[f'foot.{s}'][0])
			ends[f'foot.{s}'] = (joint(f'foot.{s}', 'head'), joint(f'toe2-1.{s}', 'head'))
			goals[f'foot.{s}'] = (rig[f'foot.{s}'][0], rig[f'toes.{s}'][0])
			ends[f'toes.{s}'] = (joint(f'toe2-1.{s}', 'head'), joint(f'toe2-2.{s}', 'head'))
			goals[f'toes.{s}'] = (rig[f'toes.{s}'][0], rig[f'toes.{s}'][1])
			for i, finger in enumerate(('thumb', 'index', 'middle', 'ring', 'pinky'), 1):
				for k in range(1, 4):
					ends[f'{finger}{k}.{s}'] = (joint(f'finger{i}-{k}.{s}', 'head'), joint(f'finger{i}-{k}.{s}', 'tail'))
					goals[f'{finger}{k}.{s}'] = rig[f'{finger}{k}.{s}']
		self.size: float = 1.76 / (self.at[:13380, 1].max() - self.at[:13380, 1].min())
		self.turns: np.ndarray = np.zeros((len(NAMES), 3, 3))
		self.moves: np.ndarray = np.zeros((len(NAMES), 3))
		for i, name in enumerate(NAMES[:-1]):
			a, b = ends[name]
			c, d = goals[name]
			long: float = float(np.linalg.norm(d - c) / max(np.linalg.norm(b - a), 1e-6))
			# as long as the rig has it, as thick as the person is; feet stand flat
			along: np.ndarray = (b - a) / np.linalg.norm(b - a)
			wide: float = self.size
			if name.startswith(('foot', 'toes')):
				turn: np.ndarray = np.eye(3)
				stretch: np.ndarray = np.eye(3) * self.size
			else:
				turn = turn_between(b - a, d - c)
				# a finger that is twice as long is no finger
				long = min(max(long, 0.75 * wide), 1.3 * wide)
				stretch = np.eye(3) * wide + (long - wide) * np.outer(along, along)
			self.turns[i] = turn @ stretch
			self.moves[i] = c - self.turns[i] @ a
		# the head by its eyes: everything in a face is where the rig has the lids and lips
		eyes: np.ndarray = (joint('eye.L', 'head') + joint('eye.R', 'head')) / 2
		apart: float = float(abs(joint('eye.L', 'head')[2] - joint('eye.R', 'head')[2]))
		goal: np.ndarray = np.array([0.0745, 1.620, 0.0])
		self.face: float = 2 * 0.0315 / apart
		self.turns[-1] = np.eye(3) * self.face
		self.moves[-1] = goal - self.face * eyes
		# soles on the ground
		feet: np.ndarray = self.place(self.at[:13380], self.source.w[:13380])[:, 1]
		self.drop: float = 0.0
		for i, name in enumerate(NAMES):
			if name.startswith(('foot', 'toes')):
				self.moves[i][1] -= float(feet.min())

	def place(self, points: np.ndarray, weights: np.ndarray) -> np.ndarray:
		"""Points that hang on the base mesh, as the rig stands."""
		moved: np.ndarray = np.einsum('bij,vj->vbi', self.turns, points) + self.moves[None]
		return np.einsum('vb,vbi->vi', weights, moved)


class Piece(object):
	"""A part of somebody that is drawn: corners, faces, and where pictures go on them."""

	def __init__(self, v: np.ndarray, vt: np.ndarray, faces: list):
		self.v: np.ndarray = v
		self.vt: np.ndarray = vt
		self.faces: list = faces

	def subdivide(self) -> 'Piece':
		"""Catmull and Clark's, for faces with any number of corners; seams stay seams."""
		v, vt = self.v, self.vt
		n: int = len(v)
		middle: np.ndarray = np.array([v[[c[0] for c in f]].mean(axis=0) for f in self.faces])
		edges: dict = {}
		touching: list = [[] for _ in range(n)]
		for k, f in enumerate(self.faces):
			for i, c in enumerate(f):
				edges.setdefault(tuple(sorted((c[0], f[(i + 1) % len(f)][0]))), []).append(k)
				touching[c[0]].append(k)
		number: dict = {}
		points: list = []
		rims: list = [[] for _ in range(n)]
		ends: list = [[] for _ in range(n)]
		for e, fs in edges.items():
			number[e] = n + len(points)
			half: np.ndarray = (v[e[0]] + v[e[1]]) / 2
			points.append((half * 2 + middle[fs[0]] + middle[fs[1]]) / 4 if len(fs) == 2 else half)
			for one in e:
				ends[one].append(half)
				if len(fs) == 1:
					rims[one].append(half)
		old: np.ndarray = v.copy()
		for i in range(n):
			if len(rims[i]) == 2:
				old[i] = (rims[i][0] + rims[i][1] + 2 * v[i]) / 4
			elif not rims[i] and touching[i]:
				m: int = len(ends[i])
				old[i] = (middle[touching[i]].mean(axis=0) + 2 * np.mean(ends[i], axis=0) + (m - 3) * v[i]) / m
		first: int = n + len(points)
		nv: np.ndarray = np.vstack([old, np.array(points), middle])
		nt: list = list(vt)
		halves: dict = {}
		faces: list = []
		for k, f in enumerate(self.faces):
			c_t: int = len(nt)
			nt.append(vt[[c[1] for c in f]].mean(axis=0))
			rim: list = []
			for i, c in enumerate(f):
				d = f[(i + 1) % len(f)]
				key: tuple = tuple(sorted((c[1], d[1])))
				if key not in halves:
					halves[key] = len(nt)
					nt.append((vt[c[1]] + vt[d[1]]) / 2)
				rim.append((number[tuple(sorted((c[0], d[0])))], halves[key]))
			for i, c in enumerate(f):
				faces.append([c, rim[i], (first + k, c_t), rim[i - 1]])
		return Piece(nv, np.array(nt), faces)

	def grow(self, by: float) -> 'Piece':
		"""Out along its normals."""
		return Piece(self.v + by * self.normals(), self.vt, self.faces)

	def normals(self) -> np.ndarray:
		out: np.ndarray = np.zeros_like(self.v)
		for f in self.faces:
			p: np.ndarray = self.v[[c[0] for c in f]]
			flat: np.ndarray = sum(np.cross(p[i] - p[0], p[i + 1] - p[0]) for i in range(1, len(f) - 1))
			for c in f:
				out[c[0]] += flat
		return out / np.maximum(np.linalg.norm(out, axis=1, keepdims=True), 1e-12)

	def write(self, path: Path) -> None:
		"""As an .rmesh, by way of plain text the packer reads."""
		normals: np.ndarray = self.normals()
		corner: dict = {}
		rows: list = []
		triangles: list = []
		for f in self.faces:
			mine: list = []
			for c in f:
				if c not in corner:
					corner[c] = len(rows)
					rows.append(np.concatenate([self.v[c[0]], normals[c[0]], self.vt[c[1]]]))
				mine.append(corner[c])
			triangles += [(mine[0], mine[i], mine[i + 1]) for i in range(1, len(mine) - 1)]
		path.parent.mkdir(parents=True, exist_ok=True)
		text: str = f'{len(rows)} {len(triangles)}\n' + '\n'.join(' '.join(f'{x:.6f}' for x in r) for r in rows) + '\n' + '\n'.join(f'{a} {b} {c}' for a, b, c in triangles) + '\n'
		done = subprocess.run([str(PACKER), str(path)], input=text, text=True, capture_output=True, check=False)
		if done.returncode != 0:
			raise SystemExit(f'make-people.py: {path}: {done.stderr}')
		print(f'  {path.relative_to(ROOT)}: {len(rows)} vertices, {len(triangles)} triangles')


def skin(body: Body, keep, smooth: int = 1) -> Piece:
	"""The faces of the body whose corners @keep wants, by their places and bone weights."""
	s: Source = body.source
	at: np.ndarray = body.place(body.at, s.w)
	wanted: np.ndarray = keep(at, s.w)
	faces: list = [f for f in s.groups['body'] if all(wanted[c[0]] for c in f)]
	piece: Piece = Piece(at, s.vt, faces)
	for _ in range(smooth):
		piece = compact(piece).subdivide()
	return compact(piece)


def compact(p: Piece) -> Piece:
	"""Without what no face uses."""
	v_new: dict = {}
	t_new: dict = {}
	faces: list = [[(v_new.setdefault(a, len(v_new)), t_new.setdefault(b, len(t_new))) for a, b in f] for f in p.faces]
	return Piece(p.v[list(v_new)], p.vt[list(t_new)], faces)


def wear(body: Body, clothes: Path) -> tuple:
	"""Something of MakeHuman's wardrobe, hung on this body: its piece, its material file, and
	the vertices of the body that are under it."""
	obj: str = ''
	material: str = ''
	scales: dict = {}
	rows: list = []
	reading: bool = False
	hiding: bool = False
	hides: list = []
	for line in clothes.read_text(errors='replace').splitlines():
		parts: list = line.split()
		if not parts or parts[0].startswith('#'):
			continue
		if parts[0] == 'obj_file':
			obj = parts[1]
		elif parts[0] == 'material':
			material = ' '.join(parts[1:])
		elif parts[0] in ('x_scale', 'y_scale', 'z_scale'):
			scales[parts[0][0]] = (int(parts[1]), int(parts[2]), float(parts[3]))
		elif parts[0] == 'verts':
			reading = True
		elif parts[0] == 'delete_verts':
			reading = False
			hiding = True
		elif hiding and re.match(r'^\d', parts[0]):
			for m in re.finditer(r'(\d+)(?:\s*-\s*(\d+))?', line):
				hides += range(int(m.group(1)), int(m.group(2) or m.group(1)) + 1)
		elif parts[0] == 'weights' or not re.match(r'^-?\d', parts[0]):
			reading = False
		elif reading:
			rows.append([float(x) for x in parts] if len(parts) >= 9 else [float(parts[0]), 0, 0, 1, 0, 0, 0, 0, 0])
	hang: np.ndarray = np.array([r[:9] for r in rows])
	index: np.ndarray = hang[:, :3].astype(int)
	share: np.ndarray = hang[:, 3:6]
	size: np.ndarray = np.array([abs(body.v[scales[a][0]][i] - body.v[scales[a][1]][i]) / scales[a][2] if a in scales else 1.0 for i, a in enumerate('xyz')])
	raw: np.ndarray = np.einsum('vk,vki->vi', share, body.v[index]) + hang[:, 6:9] * size
	weights: np.ndarray = np.einsum('vk,vkb->vb', np.clip(share, 0, None), body.source.w[index])
	weights /= np.maximum(weights.sum(axis=1, keepdims=True), 1e-9)
	_, vt, groups = read_obj(clothes.parent / obj)
	faces: list = [f for g in groups.values() for f in g]
	return Piece(body.place(to_engine(raw), weights), vt, faces), clothes.parent / material, hides


# ---------------------------------------------------------------------- pictures

def noise(p: np.ndarray, scale: float, seed: int, octaves: int = 5, gain: float = 0.55) -> np.ndarray:
	"""Clouds from 0 to 1 at places in space, so that stains go on across a seam."""
	out: np.ndarray = np.zeros(p.shape[:-1])
	size: float = 1.0
	total: float = 0.0
	for o in range(octaves):
		q: np.ndarray = p * scale * 2.0 ** o + 17.3 * seed + 5.1 * o
		cell: np.ndarray = np.floor(q).astype(np.int64)
		f: np.ndarray = q - cell
		f = f * f * (3 - 2 * f)
		value: np.ndarray = np.zeros(p.shape[:-1])
		for dx in (0, 1):
			for dy in (0, 1):
				for dz in (0, 1):
					h: np.ndarray = (cell[..., 0] + dx) * 374761393 + (cell[..., 1] + dy) * 668265263 + (cell[..., 2] + dz) * 2147483647 + seed * 1274126177
					h = (h ^ (h >> 13)) * 1274126177
					r: np.ndarray = ((h ^ (h >> 16)) & 0xffff) / 65535.0
					value += r * np.abs(1 - dx - f[..., 0]) * np.abs(1 - dy - f[..., 1]) * np.abs(1 - dz - f[..., 2])
		out += size * value
		total += size
		size *= gain
	return out / total


def spread_places(piece: Piece, size: int) -> tuple:
	"""For each dot of a picture, where on the person it is; and which dots are on them."""
	where: np.ndarray = np.zeros((size, size, 3))
	known: np.ndarray = np.zeros((size, size), bool)
	for f in piece.faces:
		for i in range(1, len(f) - 1):
			tri: list = [f[0], f[i], f[i + 1]]
			t: np.ndarray = piece.vt[[c[1] for c in tri]] * [size, -size] + [0, size]
			v: np.ndarray = piece.v[[c[0] for c in tri]]
			low: np.ndarray = np.clip(np.floor(t.min(axis=0) - 1), 0, size - 1).astype(int)
			high: np.ndarray = np.clip(np.ceil(t.max(axis=0) + 1), 0, size - 1).astype(int)
			area: float = (t[1, 0] - t[0, 0]) * (t[2, 1] - t[0, 1]) - (t[2, 0] - t[0, 0]) * (t[1, 1] - t[0, 1])
			if abs(area) < 1e-9 or (high < low).any():
				continue
			x, y = np.meshgrid(np.arange(low[0], high[0] + 1) + 0.5, np.arange(low[1], high[1] + 1) + 0.5)
			b: np.ndarray = ((x - t[0, 0]) * (t[2, 1] - t[0, 1]) - (t[2, 0] - t[0, 0]) * (y - t[0, 1])) / area
			c: np.ndarray = ((t[1, 0] - t[0, 0]) * (y - t[0, 1]) - (x - t[0, 0]) * (t[1, 1] - t[0, 1])) / area
			a: np.ndarray = 1 - b - c
			# a little over the rim, so that no seam shows
			slack: float = -1.5 / max(np.sqrt(abs(area)), 1.0)
			inside: np.ndarray = (a >= slack) & (b >= slack) & (c >= slack)
			part = (slice(low[1], high[1] + 1), slice(low[0], high[0] + 1))
			where[part][inside] = (a[..., None] * v[0] + b[..., None] * v[1] + c[..., None] * v[2])[inside]
			known[part] |= inside
	return where, known


def step(x: np.ndarray, a: float, b: float) -> np.ndarray:
	t: np.ndarray = np.clip((x - a) / (b - a), 0, 1)
	return t * t * (3 - 2 * t)


def over(color: np.ndarray, tint: tuple, share: np.ndarray) -> np.ndarray:
	return color * (1 - share[..., None]) + np.array(tint) * share[..., None]


def soil(color: np.ndarray, at: np.ndarray, dirt: float, seed: int, cloth: bool) -> np.ndarray:
	"""Dust and mud: most at the feet, the seat and the hands."""
	low: np.ndarray = step(-at[..., 1], -0.55, -0.05) * 0.8 if cloth else np.zeros(at.shape[:-1])
	hands: np.ndarray = step(-at[..., 1], -1.02, -0.90) * 0.5 if not cloth else 0.0
	cloud: np.ndarray = noise(at, 9.0, seed)
	share: np.ndarray = np.clip(dirt * ((0.18 if cloth else 0.42) + low + hands) * step(cloud, 0.34, 0.72) * 1.5, 0, 0.85)
	return over(color, (0.235, 0.185, 0.130), share)


def bleed(color: np.ndarray, at: np.ndarray, spots: list, seed: int) -> np.ndarray:
	"""Blood that is some days old: thick at its source, in runs below it, and in specks."""
	near: np.ndarray = np.full(at.shape[:-1], 9.0)
	for x, y, z, reach in spots:
		d: np.ndarray = at - [x, y, z]
		# it ran down
		below: np.ndarray = np.where(d[..., 1] < 0, 0.38, 1.25)
		near = np.minimum(near, np.sqrt(d[..., 0] ** 2 + (d[..., 1] * below) ** 2 + d[..., 2] ** 2) / reach)
	wet: np.ndarray = near < 1.8
	if not wet.any():
		return color
	rough: np.ndarray = noise(at[wet] * [1.0, 0.33, 1.0], 42.0, seed, 5, 0.62)
	share: np.ndarray = 0.93 * step(rough - 0.55 * near[wet] - 0.14, 0.02, 0.17)
	tint: np.ndarray = np.array([0.155, 0.020, 0.014]) * (0.55 + 0.9 * noise(at[wet], 90.0, seed + 3, 3)[..., None])
	out: np.ndarray = color.copy()
	out[wet] = color[wet] * (1 - share[..., None]) + tint * share[..., None]
	return out


def stubble(color: np.ndarray, at: np.ndarray, tint: tuple, seed: int) -> np.ndarray:
	"""A beard of some weeks: short hairs on cheeks, chin, lip and throat, thicker at the chin."""
	x, y, z = at[..., 0], at[..., 1], np.abs(at[..., 2])
	# from the ear down to the corner of the mouth, and not on the lips
	line: np.ndarray = 1.585 - 0.30 * np.clip(x - 0.02, 0, 0.06) - 0.15 * np.clip(0.055 - z, 0, 0.03)
	area: np.ndarray = step(line - y, -0.006, 0.012) * step(y, 1.455, 1.490) * step(x, -0.005, 0.022)
	lip: np.ndarray = np.exp(-((y - 1.5625) / 0.0055) ** 2) * step(-z, -0.030, -0.018) * step(x, 0.075, 0.088)
	mouth: np.ndarray = np.sqrt(((y - 1.5455) / 0.0115) ** 2 + (z / 0.027) ** 2)
	area = np.maximum(area * step(mouth, 0.95, 1.25), lip)
	hairs: np.ndarray = noise(at * [1.0, 0.40, 1.0], 1500.0, seed, 2)
	patchy: np.ndarray = noise(at, 55.0, seed + 2, 3)
	share: np.ndarray = np.clip(area * (0.34 + 0.34 * step(patchy, 0.25, 0.70) + 0.30 * step(hairs, 0.25, 0.75)), 0, 0.88)
	return over(color, tint, share)


def crop(color: np.ndarray, at: np.ndarray, tint: tuple, seed: int) -> np.ndarray:
	"""Hair that was cut with clippers: on the skull, down to the temples and round the ears."""
	x, y, z = at[..., 0], at[..., 1], np.abs(at[..., 2])
	# the line goes up over the forehead and down behind the ear
	line: np.ndarray = np.where(x > 0.030, 1.672 + 0.30 * np.clip(0.045 - z, -0.02, 0.02), np.where(x > -0.030, 1.640, 1.560 + 0.9 * np.clip(x + 0.075, 0, 0.045)))
	area: np.ndarray = step(y - line + 0.004 * noise(at, 160.0, seed, 2), -0.004, 0.012)
	ear: np.ndarray = np.sqrt(((x + 0.012) / 0.030) ** 2 + ((y - 1.610) / 0.040) ** 2)
	area = area * step(ear, 0.95, 1.20)
	hairs: np.ndarray = noise(at, 1300.0, seed + 1, 2)
	return over(color, tint, np.clip(area * (0.66 + 0.30 * step(hairs, 0.2, 0.8)), 0, 0.95))


def sicken(color: np.ndarray, at: np.ndarray, seed: int) -> np.ndarray:
	"""Skin of the infected: the blood has left it, veins show, and it is bruised."""
	light: np.ndarray = color.mean(axis=-1, keepdims=True)
	pale: np.ndarray = (0.30 * color + 0.70 * light) * np.array([0.86, 0.90, 0.80])
	bruise: np.ndarray = step(noise(at, 20.0, seed), 0.50, 0.74)
	pale = pale * (1 - 0.55 * bruise[..., None] * (1 - np.array([0.62, 0.42, 0.52])))
	bent: np.ndarray = at + 0.012 * (np.stack([noise(at, 30.0, seed + k, 3) for k in (5, 6, 7)], axis=-1) - 0.5) * 2
	vein: np.ndarray = 1 - step(np.abs(noise(bent, 24.0, seed + 9, 2) - 0.5), 0.004, 0.030)
	pale = over(pale, (0.20, 0.20, 0.27), 0.36 * vein * step(noise(at, 11.0, seed + 11), 0.40, 0.60))
	# round the eyes it is dark
	for z in (-0.0315, 0.0315):
		far = np.linalg.norm((at - [0.090, 1.617, z]) * [1.0, 1.25, 1.0], axis=-1)
		pale = over(pale, (0.15, 0.075, 0.085), 0.72 * (1 - step(far, 0.012, 0.036)))
	return pale


def paint(source: Path, out: Path, size: int, piece: Piece, look: dict, seed: int, cloth: bool) -> None:
	"""A picture of MakeHuman, in the colours and the state this person is in."""
	from PIL import Image
	image = Image.open(source)
	alpha = image.convert('RGBA').getchannel('A').resize((size, size), Image.LANCZOS) if look.get('alpha') else None
	color: np.ndarray = np.asarray(image.convert('RGB').resize((size, size), Image.LANCZOS)).astype(float) / 255.0
	color = np.clip((color.mean(axis=-1, keepdims=True) + look.get('saturation', 1.0) * (color - color.mean(axis=-1, keepdims=True))) * np.array(look.get('tint', (1, 1, 1))), 0, 1)
	if look.get('infected') or look.get('dirt') or look.get('blood') or look.get('beard') or look.get('crop'):
		at, known = spread_places(piece, size)
		# only the dots that are on somebody: most of a picture is not
		at = at[known]
		mine: np.ndarray = color[known]
		if look.get('infected') and not cloth:
			mine = sicken(mine, at, seed)
		if look.get('beard'):
			mine = stubble(mine, at, look['beard'], seed)
		if look.get('crop'):
			mine = crop(mine, at, look['crop'], seed)
		if look.get('dirt'):
			mine = soil(mine, at, look['dirt'], seed, cloth)
		if look.get('blood'):
			mine = bleed(mine, at, look['blood'], seed)
		color[known] = mine
	picture = Image.fromarray((np.clip(color, 0, 1) * 255 + 0.5).astype(np.uint8))
	if alpha is not None:
		# under what is clear goes the colour of the hair, or its edge shines
		thick: np.ndarray = np.asarray(alpha) > 150
		if thick.any():
			color[~thick] = 0.35 * color[~thick].clip(0, color[thick].mean(axis=0)) + 0.65 * color[thick].mean(axis=0)
			picture = Image.fromarray((np.clip(color, 0, 1) * 255 + 0.5).astype(np.uint8))
		picture = picture.convert('RGBA')
		picture.putalpha(alpha)
	else:
		picture = picture.quantize(256, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.FLOYDSTEINBERG)
	out.parent.mkdir(parents=True, exist_ok=True)
	picture.save(out, optimize=True)


def find_picture(material: Path, key: str) -> Path:
	for line in material.read_text(errors='replace').splitlines():
		if line.startswith(key):
			return material.parent / line.split(None, 1)[1].strip()
	return None


def write_material(path: Path, about: str, keys: dict) -> None:
	path.write_text(f'# {path.name} - {about}\n#\n# Copyright 2027 Zach Podbielniak\n# SPDX-License-Identifier: AGPL-3.0-or-later\n#\n# Written by tools/make-people.py; the pictures come from MakeHuman (CC0).\n'
	                f'version: 1\nname: {path.stem}\n' + ''.join(f'{k}: {v}\n' for k, v in keys.items()))


# ---------------------------------------------------------------------- the cast

MOUTH: tuple = (0.100, 1.530, 0.0, 0.085)
CHEST: tuple = (0.120, 1.400, 0.02, 0.30)
LEFT_HAND: tuple = (0.03, 0.90, -0.52, 0.22)
RIGHT_HAND: tuple = (0.03, 0.90, 0.52, 0.22)
SIDE: tuple = (0.06, 1.16, 0.15, 0.22)
NECK: tuple = (0.02, 1.47, -0.055, 0.12)
BITTEN: list = [MOUTH, CHEST, LEFT_HAND, RIGHT_HAND]

CAST: dict = {
	'survivor': {
		'name': 'Survivor', 'about': 'the one who plays', 'shape': {'old': 0.30, 'muscle': 0.66, 'weight': 0.52, 'face': {'chin-width-incr': 0.5, 'chin-prominent-incr': 0.35, 'nose-hump-incr': 0.5, '*-cheek-bones-incr': 0.5, 'head-rectangular': 0.4, 'nose-scale-vert-incr': 0.3}},
		'skin': 'middleage_caucasian_male', 'eyes': 'bluegreen', 'hair': 'short02', 'hair_tint': (0.62, 0.50, 0.42), 'brows': 'eyebrow012', 'beard': (0.23, 0.17, 0.12),
		'suit': 'male_casualsuit05', 'suit_look': {'tint': (0.80, 0.74, 0.60), 'saturation': 0.7, 'dirt': 0.9}, 'shoes': 'shoes03', 'dirt': 0.45, 'wears': ['carrier', 'pack'], 'hat': ('beanie', '[0.42, 0.40, 0.33]')},
	'driver': {
		'name': 'Mara', 'about': 'who drives in front', 'shape': {'man': 0.0, 'old': 0.22, 'muscle': 0.62, 'weight': 0.42, 'face': {'*-cheek-bones-incr': 0.6, 'chin-triangle': 0.3, 'nose-point-up': 0.3, 'head-oval': 0.5}},
		'skin': 'middleage_caucasian_female', 'eyes': 'brown', 'hair': 'ponytail01', 'hair_tint': (0.55, 0.42, 0.36), 'brows': 'eyebrow010',
		'suit': 'male_casualsuit05', 'suit_look': {'tint': (1.15, 0.72, 0.52), 'saturation': 0.55, 'dirt': 0.8}, 'shoes': 'shoes03', 'dirt': 0.35, 'wears': ['carrier']},
	'scout': {
		'name': 'Joss', 'about': 'the third of the group', 'shape': {'old': 0.12, 'muscle': 0.74, 'weight': 0.50, 'race': {'african': 1.0}, 'face': {'head-oval': 0.4, 'chin-width-incr': 0.3}},
		'skin': 'young_african_male', 'eyes': 'brown', 'hair': None, 'crop': (0.030, 0.026, 0.024), 'hair_tint': (0.30, 0.28, 0.27), 'brows': 'eyebrow002', 'beard': (0.055, 0.045, 0.040),
		'suit': 'male_casualsuit01', 'suit_look': {'tint': (0.95, 0.98, 0.80), 'saturation': 0.45, 'dirt': 0.9}, 'shoes': 'shoes04', 'dirt': 0.3, 'wears': ['carrier', 'pack']},
	'hostile-a': {
		'name': 'Hostile', 'about': 'of those who come for the house: helmet', 'shape': {'old': 0.35, 'muscle': 0.78, 'weight': 0.66, 'face': {'head-square': 0.7, 'nose-width1-incr': 0.6, 'chin-width-incr': 0.7, 'neck-scale-horiz-incr': 0.5}},
		'skin': 'old_caucasian_male', 'eyes': 'grey', 'hair': None, 'brows': 'eyebrow009', 'beard': (0.30, 0.27, 0.24),
		'suit': 'male_casualsuit05', 'suit_look': {'tint': (0.42, 0.42, 0.46), 'saturation': 0.3, 'dirt': 1.0}, 'shoes': 'shoes03', 'dirt': 0.6, 'wears': ['carrier'], 'hat': ('combat-helmet', '[0.42, 0.42, 0.40]')},
	'hostile-b': {
		'name': 'Hostile', 'about': 'of those who come for the house: a black cap of wool', 'shape': {'old': 0.1, 'muscle': 0.55, 'weight': 0.35, 'face': {'head-invertedtriangular': 0.7, 'nose-curve-convex': 0.6, '*-eye-eyefold-down': 0.5}},
		'skin': 'young_caucasian_male2', 'eyes': 'ice', 'hair': None, 'crop': (0.17, 0.115, 0.075), 'brows': 'eyebrow005', 'beard': (0.19, 0.12, 0.075),
		'suit': 'male_casualsuit01', 'suit_look': {'tint': (0.50, 0.46, 0.40), 'saturation': 0.3, 'dirt': 1.0}, 'shoes': 'shoes03', 'dirt': 0.7, 'wears': ['carrier', 'pack'], 'hat': ('beanie', '[0.10, 0.10, 0.11]')},
	'hostile-c': {
		'name': 'Hostile', 'about': 'of those who come for the house: a band round the head', 'shape': {'old': 0.25, 'muscle': 0.66, 'weight': 0.48, 'race': {'asian': 1.0}, 'face': {'head-diamond': 0.5, '*-cheek-bones-incr': 0.5}},
		'skin': 'middleage_asian_male', 'eyes': 'brown', 'hair': 'short01', 'hair_tint': (0.55, 0.52, 0.52), 'brows': 'eyebrow004', 'beard': (0.06, 0.05, 0.045),
		'suit': 'male_casualsuit03', 'suit_look': {'tint': (0.60, 0.55, 0.50), 'saturation': 0.4, 'dirt': 1.0}, 'shoes': 'shoes04', 'dirt': 0.6, 'wears': ['carrier'], 'hat': ('headband', '[0.15, 0.15, 0.16]')},
	'infected-a': {
		'name': 'Infected', 'about': 'one of the infected: a white shirt once', 'shape': {'old': 0.45, 'muscle': 0.42, 'weight': 0.22, 'face': {'*-cheek-volume-decr': 0.9, '*-cheek-inner-decr': 0.6, 'head-age-incr': 0.5, '*-eye-bag-incr': 0.6}},
		'skin': 'middleage_caucasian_male', 'eyes': 'ice', 'hair': 'short02', 'hair_tint': (0.42, 0.37, 0.32), 'brows': 'eyebrow003', 'infected': True,
		'suit': 'male_casualsuit06', 'suit_look': {'tint': (0.62, 0.58, 0.49), 'saturation': 0.6, 'dirt': 1.5, 'blood': [CHEST, SIDE]}, 'shoes': 'shoes04', 'dirt': 0.9, 'blood': BITTEN},
	'infected-b': {
		'name': 'Infected', 'about': 'one of the infected: overalls', 'shape': {'old': 0.75, 'muscle': 0.50, 'weight': 0.58, 'face': {'*-cheek-volume-decr': 0.6, 'head-fat-incr': 0.3, 'nose-volume-incr': 0.6, '*-eye-bag-incr': 0.8}},
		'skin': 'old_caucasian_male', 'eyes': 'ice', 'hair': None, 'brows': 'eyebrow009', 'infected': True,
		'suit': 'male_worksuit01', 'suit_look': {'tint': (0.50, 0.50, 0.52), 'saturation': 0.55, 'dirt': 1.7, 'blood': [CHEST]}, 'shoes': 'shoes03', 'dirt': 1.0, 'blood': BITTEN + [NECK]},
	'infected-c': {
		'name': 'Infected', 'about': 'one of the infected: long hair', 'shape': {'man': 0.0, 'old': 0.3, 'muscle': 0.35, 'weight': 0.22, 'face': {'*-cheek-volume-decr': 0.9, '*-eye-bag-incr': 0.5, 'head-oval': 0.5}},
		'skin': 'middleage_caucasian_female', 'eyes': 'ice', 'hair': 'long01', 'hair_tint': (0.40, 0.34, 0.30), 'brows': 'eyebrow001', 'infected': True,
		'suit': 'male_casualsuit03', 'suit_look': {'tint': (0.62, 0.56, 0.50), 'saturation': 0.6, 'dirt': 1.5, 'blood': [CHEST, SIDE]}, 'shoes': 'shoes04', 'dirt': 0.9, 'blood': BITTEN},
	'infected-d': {
		'name': 'Infected', 'about': 'one of the infected: a suit and tie', 'shape': {'old': 0.35, 'muscle': 0.5, 'weight': 0.45, 'race': {'african': 1.0}, 'face': {'*-cheek-volume-decr': 0.8, '*-eye-bag-incr': 0.5}},
		'skin': 'middleage_african_male', 'eyes': 'ice', 'hair': None, 'crop': (0.045, 0.040, 0.036), 'hair_tint': (0.30, 0.28, 0.27), 'brows': 'eyebrow002', 'infected': True,
		'suit': 'male_elegantsuit01', 'suit_look': {'tint': (0.95, 0.92, 0.86), 'dirt': 1.8, 'blood': [CHEST]}, 'shoes': 'shoes01', 'dirt': 0.9, 'blood': BITTEN},
}

ENGINE: str = '../../deps/libregnum/examples/data/photoreal-game/people'
LIMBS: str = 'hips spine chest clavicle.* upper_arm.* lower_arm* upper_leg.* lower_leg.*'


def make(source: Source, rig: dict, key: str) -> None:
	who: dict = CAST[key]
	print(key)
	folder: Path = OUT / key
	seed: int = sum(map(ord, key)) % 97
	body: Body = Body(source, who['shape'], rig)
	parts: list = []
	hidden: set = set()
	ill: bool = who.get('infected', False)

	def hang(name: str, clothes: Path, look: dict, size: int, bones: str, material: dict, levels: str, smooth: int = 0) -> None:
		piece, mhmat, hides = wear(body, clothes)
		hidden.update(hides)
		if name == 'hair' and who.get('hat') and who['hat'][0] != 'headband':
			piece = compact(Piece(piece.v, piece.vt, [f for f in piece.faces if max(piece.v[c[0]][1] - 0.10 * piece.v[c[0]][0] for c in f) < 1.652]))
		for _ in range(smooth):
			piece = piece.subdivide()
		piece.write(folder / f'{name}.rmesh')
		paint(find_picture(mhmat, 'diffuseTexture'), folder / f'{name}.png', size, piece, look, seed, True)
		pictures: dict = {'albedo': f'{name}.png'}
		relief: Path = find_picture(mhmat, 'normalmapTexture') if size >= 1024 and not look.get('alpha') else None
		if relief is not None and relief.exists():
			from PIL import Image
			Image.open(relief).convert('RGB').resize((1024, 1024) if key == 'survivor' else (768, 768), Image.LANCZOS).quantize(256).save(folder / f'{name}-normal.png', optimize=True)
			pictures['normal'] = f'{name}-normal.png'
		write_material(folder / f'{name}.rmat', f'{name} of {who["name"]}', {**material, 'textures': '{' + ', '.join(f'{k}: {v}' for k, v in pictures.items()) + '}'})
		parts.append(f'{{name: {name}, mesh: bodies/{key}/{name}.rmesh, material: bodies/{key}/{name}.rmat, bones: {bones}, levels: {levels}}}')

	cloth: dict = {'metallic': 0, 'roughness': 0.88, 'double_sided': 'true'}
	hang('suit', source.find(f'{who["suit"]}.mhclo'), who['suit_look'], 2048 if key == 'survivor' else 1024, LIMBS, cloth, '[1, 0.45, 0.12]')
	hang('shoes', source.find(f'{who["shoes"]}.mhclo'), {'tint': (0.80, 0.68, 0.55), 'dirt': 1.2}, 1024, 'lower_leg.* foot.* toes.*', {'metallic': 0, 'roughness': 0.6}, '[1, 0.4, 0.1]')
	# what clothes cover is left out; of the rest only the head and the arms
	hide: np.ndarray = np.zeros(len(source.v), bool)
	hide[[i for i in hidden if i < len(hide)]] = True
	arm: list = [i for i, n in enumerate(NAMES) if n.startswith(('upper_arm', 'lower_arm', 'hand', 'thumb', 'index', 'middle', 'ring', 'pinky'))]
	picture: Path = find_picture(source.find(f'{who["skin"]}.mhmat'), 'diffuseTexture')
	look: dict = {'infected': ill, 'dirt': who.get('dirt', 0.0), 'blood': who.get('blood'), 'beard': who.get('beard'), 'crop': who.get('crop')}
	bare: Piece = skin(body, lambda at, w: ~hide, 0)
	paint(picture, folder / 'skin.png', 2048 if key in ('survivor', 'driver', 'scout') else 1536, bare, look, seed, False)
	write_material(folder / 'skin.rmat', f'skin of {who["name"]}', {'metallic': 0, 'roughness': 0.54 if not ill else 0.62, 'subsurface': 0.32 if not ill else 0.2, 'subsurface_radius': 0.007, 'textures': '{albedo: skin.png}'})
	skin(body, lambda at, w: ~hide & (w[:, arm].sum(axis=1) < 0.5) & (at[:, 1] > 1.2), 1).write(folder / 'head.rmesh')
	skin(body, lambda at, w: ~hide & (w[:, arm].sum(axis=1) >= 0.4), 1).write(folder / 'arms.rmesh')
	parts.insert(0, f'{{name: head, mesh: bodies/{key}/head.rmesh, material: bodies/{key}/skin.rmat, bones: neck head chest clavicle.* jaw lid* brow* corner* lip* cheek*, levels: [1, 0.45, 0.12]}}')
	parts.insert(1, f'{{name: hands, mesh: bodies/{key}/arms.rmesh, material: bodies/{key}/skin.rmat, bones: upper_arm.* lower_arm* hand.* thumb* index* middle* ring* pinky*, levels: [1, 0.4, 0.1]}}')
	# eyes, one by one: each has a bone
	eyes, _, _ = wear(body, source.find('low-poly.mhclo'))
	for side, sign in (('left', -1), ('right', 1)):
		one: Piece = compact(Piece(eyes.v, eyes.vt, [f for f in eyes.faces if all(eyes.v[c[0]][2] * sign > 0 for c in f)]))
		one.subdivide().write(folder / f'eye-{side}.rmesh')
		parts.insert(2, f'{{name: eye {side}, mesh: bodies/{key}/eye-{side}.rmesh, material: bodies/{key}/eye.rmat, bones: eye.{side[0].upper()}, levels: [1, 0.4, 0]}}')
	paint(source.find(f'{who["eyes"]}_eye.png'), folder / 'eye.png', 512, eyes, {'tint': (0.80, 0.78, 0.76) if not ill else (0.95, 0.72, 0.62), 'saturation': 0.62 if not ill else 0.5}, seed, True)
	write_material(folder / 'eye.rmat', f'eyes of {who["name"]}', {'metallic': 0, 'roughness': 0.3, 'clearcoat': 1, 'clearcoat_roughness': 0.03, 'textures': '{albedo: eye.png}'})
	# what grows
	strand: dict = {'metallic': 0, 'roughness': 0.9, 'double_sided': 'true', 'blend': 'cutout', 'alpha_cutoff': 0.38}
	tint: tuple = who.get('hair_tint', (0.5, 0.45, 0.4))
	hang('teeth', source.find('teeth_base.mhclo'), {'tint': (0.85, 0.80, 0.68) if not ill else (0.62, 0.50, 0.36)}, 512, 'head jaw', {'metallic': 0, 'roughness': 0.3}, '[1, 0.3, 0]')
	hang('lashes', source.find('eyelashes01.mhclo'), {'alpha': True, 'tint': (0.3, 0.3, 0.3)}, 512, 'head lid*', strand, '[1, 0, 0]')
	hang('brows', source.find(f'{who["brows"]}.mhclo'), {'alpha': True, 'tint': tint}, 512, 'head brow*', strand, '[1, 0.6, 0]')
	if who.get('hair'):
		hang('hair', source.find(f'{who["hair"]}.mhclo'), {'alpha': True, 'tint': tint}, 1024, 'head neck' + (' chest' if who['hair'] in ('long01', 'ponytail01') else ''), strand, '[1, 0.6, 0.25]')
	for thing in who.get('wears', []):
		parts.append(f'{{name: {thing}, mesh: {thing}.mesh.yaml, material: {ENGINE}/canvas.rmat, texture: nylon.texture.yaml, texture_size: 1536, bones: {"chest" if thing == "pack" else "spine chest"}}}')
	if who.get('hat'):
		parts.append(f'{{name: hat, wear: "hat:{who["hat"][0]}", on: head, color: {who["hat"][1]}}}')
	(OUT.parent / f'{key}.person.yaml').write_text(f'# {key}.person.yaml - {who["about"]}\n#\n# Copyright 2027 Zach Podbielniak\n# SPDX-License-Identifier: AGPL-3.0-or-later\n#\n# Written by tools/make-people.py.\n'
		f'version: 1\nname: {who["name"]}\nrig: person.rig.yaml\nmotion: {"infected" if ill else "survivor"}.ranim\nparts:\n' + ''.join(f'  - {p}\n' for p in parts))


if __name__ == '__main__':
	if len(sys.argv) < 2 or sys.argv[1] in ('-h', '--help'):
		print(__doc__)
		sys.exit(0 if len(sys.argv) > 1 else 2)
	everything: Source = Source(Path(sys.argv[1]))
	bones: dict = read_rig()
	for wanted in sys.argv[2:] or list(CAST):
		make(everything, bones, wanted)
