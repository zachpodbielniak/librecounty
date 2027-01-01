#!/bin/bash
# film.sh - renders the chapters of the demo, and joins them to one film
#
# Copyright 2027 Zach Podbielniak
# SPDX-License-Identifier: AGPL-3.0-or-later
#
# Every chapter is a file of its own in films/parts/; one that is there already is not made
# again, so that it can be stopped and go on.

set -euo pipefail

usage () {
	echo 'usage: tools/film.sh [WIDTH HEIGHT [CHAPTER ...]]'
	echo
	echo '  1920 1080 and all chapters, when nothing is said'
	echo
	echo 'options:'
	echo '  -h, --help      this'
	echo '  --license       AGPL-3.0-or-later'
	echo
	echo 'example: a quick one'
	echo '  tools/film.sh 960 540'
}

case "${1:-}" in
	-h|--help) usage; exit 0 ;;
	--license) echo 'AGPL-3.0-or-later'; exit 0 ;;
esac
cd "$(dirname "$0")/.."
width="${1:-1920}"; height="${2:-1080}"
shift "$(( $# < 2 ? $# : 2 ))"
chapters=("$@")
(( ${#chapters[@]} )) || chapters=(lake station loot night farm raid bunker)
program="${LIBRECOUNTY:-build/release/librecounty}"
parts="films/parts-${height}"
mkdir -p "${parts}"
list="${parts}/list.txt"
: > "${list}"
for chapter in "${chapters[@]}"
do
	part="${parts}/${chapter}.mp4"
	if [[ ! -s "${part}" ]]
	then
		echo "${chapter} ..."
		"${program}" --chapter "${chapter}" --film "${parts}/new.mp4" --width "${width}" --height "${height}" 2> "${parts}/${chapter}.log"
		mv "${parts}/new.mp4" "${part}"
	fi
	echo "file '${chapter}.mp4'" >> "${list}"
done
ffmpeg -loglevel error -y -f concat -safe 0 -i "${list}" -c copy -movflags +faststart "films/librecounty-${height}.mp4"
echo "films/librecounty-${height}.mp4"
