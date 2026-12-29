#!/bin/sh
# build/dusk_version.h from VERSION, for the programs' version resources
# and About boxes:  tools/version_h.sh <VERSION file> <out.h>
V=$(tr -d ' \r\n' < "$1")
A=$(echo "$V" | cut -d. -f1); B=$(echo "$V" | cut -d. -f2); C=$(echo "$V" | cut -d. -f3)
T=$2.tmp
printf '#define DUSK_V1 %s\n#define DUSK_V2 %s\n#define DUSK_V3 %s\n#define DUSK_VER_STR "%s"\n' "$A" "$B" "${C:-0}" "$V" > "$T"
if cmp -s "$T" "$2"; then rm -f "$T"; else mv "$T" "$2"; fi
