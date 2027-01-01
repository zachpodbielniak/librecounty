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
	echo
	echo '  SEED    another number, other places'
	echo '  COUNT   how many in each rectangle, at most'
	echo '  APART   metres between two of them, at least'
	echo
	echo 'options:'
	echo '  -h, --help      this'
	echo '  --license       AGPL-3.0-or-later'
	echo
	echo 'example: 20 trees on both sides of a track along X'
	echo '  tools/scatter.sh 7 20 4 -60 -30 60 -8 -60 8 60 30'
}

case "${1:-}" in
	-h|--help) usage; exit 0 ;;
	--license) echo 'AGPL-3.0-or-later'; exit 0 ;;
esac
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
