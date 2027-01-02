#!/bin/bash
# scatter.sh - places for single trees and stones of a landscape
#
# Copyright 2027 Zach Podbielniak
# SPDX-License-Identifier: AGPL-3.0-or-later
#
# Prints "x z, x z, ..." for the points: of a plant in a .landscape.yaml.  The same seed
# gives the same places.  Lines of trees look planted; these are thrown, and none stands
# nearer to another than it is told.

set -euo pipefail

usage () {
	echo 'usage: tools/scatter.sh SEED COUNT APART X0 Z0 X1 Z1 [X0 Z0 X1 Z1 ...]'
	echo '       tools/scatter.sh --along "X Z, X Z, ..." SEED COUNT APART NEAR FAR FROM UNTIL SIDE'
	echo
	echo '  SEED    another number, other places'
	echo '  COUNT   how many in each rectangle, or along the track, at most'
	echo '  APART   metres between two of them, at least'
	echo '  NEAR    metres from the middle of the track, at least, and FAR at most'
	echo '  FROM    X of the track where they begin, and UNTIL where they end'
	echo '  SIDE    -1 left of who drives along +X, 1 right, 0 both'
	echo
	echo 'options:'
	echo '  -h, --help      this'
	echo '  --license       AGPL-3.0-or-later'
	echo
	echo 'example: 20 trees on both sides of a track along X'
	echo '  tools/scatter.sh 7 20 4 -60 -30 60 -8 -60 8 60 30'
	echo 'example: spruces whose branches hang into a track'
	echo '  tools/scatter.sh --along "-60 0, 0 4, 60 0" 7 20 3 2.6 3.4 -60 60 0'
}

case "${1:-}" in
	-h|--help) usage; exit 0 ;;
	--license) echo 'AGPL-3.0-or-later'; exit 0 ;;
esac

# the same smooth curve through the points as roads and drive lines have
scatter_along () {
	awk -v track="${1}" -v seed="${2}" -v count="${3}" -v apart="${4}" -v near="${5}" -v far="${6}" -v from="${7}" -v until="${8}" -v side="${9}" '
	function curve(a, b, c, d, t) {
		return 0.5 * (2 * b + (c - a) * t + (2 * a - 5 * b + 4 * c - d) * t * t + (3 * b - a - 3 * c + d) * t * t * t)
	}
	BEGIN {
		srand (seed); w = 0; n = 0
		m = split (track, part, /,[ ]*/)
		for (i = 1; i <= m; i++) { split (part[i], xz, " "); tx[i] = xz[1]; tz[i] = xz[2] }
		tx[0] = tx[1]; tz[0] = tz[1]; tx[m + 1] = tx[m]; tz[m + 1] = tz[m]
		for (i = 1; i < m; i++)
			for (k = 0; k < 40; k++) {
				x = curve(tx[i - 1], tx[i], tx[i + 1], tx[i + 2], k / 40)
				if (x < from || x > until) continue
				wx[w] = x; wz[w++] = curve(tz[i - 1], tz[i], tz[i + 1], tz[i + 2], k / 40)
			}
		if (w < 2) exit 1
		for (try = 0; try < count * 60 && n < count; try++) {
			j = int (rand () * (w - 1))
			dx = wx[j + 1] - wx[j]; dz = wz[j + 1] - wz[j]; size = sqrt (dx * dx + dz * dz)
			if (size < 1e-6) continue
			off = (near + rand () * (far - near)) * (side != 0 ? side : (rand () < 0.5 ? -1 : 1)); t = rand ()
			x = wx[j] + t * dx - off * dz / size; z = wz[j] + t * dz + off * dx / size; free = 1
			for (i = 0; i < n && free; i++)
				if ((x - px[i]) ^ 2 + (z - pz[i]) ^ 2 < apart * apart) free = 0
			if (!free) continue
			px[n] = x; pz[n++] = z
			printf "%s%.1f %.1f", (n > 1 ? ", " : ""), x, z
		}
		print ""
	}'
}

if [[ "${1:-}" == --along ]]
then
	if (( $# != 10 ))
	then
		usage >&2
		exit 2
	fi
	shift
	scatter_along "$@"
	exit 0
fi
if (( $# < 7 || ($# - 3) % 4 != 0 ))
then
	usage >&2
	exit 2
fi

seed="${1}"; count="${2}"; apart="${3}"
shift 3
printf '%s %s %s %s\n' "$@" | awk -v seed="${seed}" -v count="${count}" -v apart="${apart}" '
	BEGIN { srand (seed); n = 0 }
	{
		got = 0
		for (try = 0; try < count * 30 && got < count; try++) {
			x = $1 + rand () * ($3 - $1); z = $2 + rand () * ($4 - $2); free = 1
			for (i = 0; i < n && free; i++)
				if ((x - px[i]) ^ 2 + (z - pz[i]) ^ 2 < apart * apart) free = 0
			if (!free) continue
			px[n] = x; pz[n++] = z; got++
			printf "%s%.1f %.1f", (n > 1 ? ", " : ""), x, z
		}
	}
	END { print "" }'
