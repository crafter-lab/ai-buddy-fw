#!/bin/bash
# host test of the xiaozhi protocol module; needs the cJSON sources from a launcher build (managed_components/espressif__cjson)
set -e; D=$(cd "$(dirname "$0")" && pwd); A=$D/../../firmware/launcher/components/ai_buddy_apps
CJ=${CJSON_DIR:-$HOME/build/ai-buddy-fw/work/wt-lock3/managed_components/espressif__cjson/cJSON}
cc -O1 -g -Wall -fsanitize=address,undefined -Wno-deprecated-declarations -I $D/stub -I $A -I $CJ -o /tmp/t_xz_proto $D/t_xz_proto.c $A/ab_xz_proto.c $CJ/cJSON.c
/tmp/t_xz_proto
