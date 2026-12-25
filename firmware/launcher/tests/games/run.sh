#!/bin/sh
set -eu
cd "$(dirname "$0")"
src=../../components/ai_buddy_apps
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cc -std=c11 -Wall -Wextra -Werror "$@" -I"$src" t_wave1.c "$src/ab_pokepet.c" "$src/ab_game_models.c" -lm -o "$tmp/t_wave1"
"$tmp/t_wave1"
cc -std=c11 -Wall -Wextra -Werror "$@" -I"$src" t_089.c "$src/ab_calc_model.c" "$src/ab_radar_model.c" -lm -o "$tmp/t_089"
"$tmp/t_089"
cc -std=c11 -Wall -Wextra -Werror "$@" -I"$src" t_0891.c "$src/ab_sfx_synth.c" "$src/ab_gyro.c" -lm -o "$tmp/t_0891"
"$tmp/t_0891"
cc -std=c11 -Wall -Wextra -Werror "$@" -I"$src" t_090.c "$src/ab_ota_core.c" -o "$tmp/t_090"
"$tmp/t_090"
cc -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined -I../../components/ai_buddy_apps t_091.c ../../components/ai_buddy_apps/ab_patio_dm.c -o /tmp/t_091 && /tmp/t_091
cc -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined -I../../components/ai_buddy_apps t_092.c ../../components/ai_buddy_apps/ab_patio_approval.c ../../components/ai_buddy_apps/ab_patio_tts.c ../../components/ai_buddy_apps/ab_patio_dm.c -o /tmp/t_092 && /tmp/t_092
cc -std=c11 -Wall -Wextra -Werror -Wno-missing-field-initializers -DAB_HOST_NO_LVGL_RENDER -fsanitize=address,undefined -I../../components/ai_buddy_apps -I../../../../tools/world-test/shim t_093.c ../../components/ai_buddy_apps/ab_pets.c ../../components/ai_buddy_apps/ab_world.c ../../components/ai_buddy_apps/ab_patio_feed.c -lm -o /tmp/t_093 && /tmp/t_093
cc -std=c11 -Wall -Wextra -Werror -Wno-missing-field-initializers -DAB_HOST_NO_LVGL_RENDER -fsanitize=address,undefined -I../../components/ai_buddy_apps -I../../../../tools/world-test/shim t_094.c ../../components/ai_buddy_apps/ab_auto_face.c ../../components/ai_buddy_apps/ab_pets.c -lm -o /tmp/t_094 && /tmp/t_094
