#!/bin/bash
# sheet.sh - several pictures on one sheet, two in a row
#
# Copyright 2027 Zach Podbielniak
# SPDX-License-Identifier: AGPL-3.0-or-later

set -euo pipefail

case "${1:-}" in
	-h|--help) printf 'usage: tools/sheet.sh OUT.jpg PICTURE...\n\nexample: tools/sheet.sh sheet.jpg shots/a.png shots/b.png\n'; exit 0 ;;
	--license) echo 'AGPL-3.0-or-later'; exit 0 ;;
esac
(( $# >= 2 )) || { "${0}" --help >&2; exit 2; }
out="${1}"
shift
inputs=()
for picture in "$@"
do
	inputs+=(-i "${picture}")
done
filter=''
layout=''
for (( i = 0; i < $#; i++ ))
do
	filter+="[${i}:v]scale=960:540[v${i}];"
	layout+="${layout:+|}$(( i % 2 * 960 ))_$(( (i - i % 2) * 270 ))"
done
for (( i = 0; i < $#; i++ ))
do
	filter+="[v${i}]"
done
if (( $# == 1 ))
then
	ffmpeg -v error -y "${inputs[@]}" -vf scale=960:540 -frames:v 1 -update 1 "${out}"
else
	ffmpeg -v error -y "${inputs[@]}" -filter_complex "${filter}xstack=inputs=$#:layout=${layout}:fill=black" -frames:v 1 -update 1 "${out}"
fi
