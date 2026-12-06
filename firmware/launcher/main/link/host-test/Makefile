# Host tests for the hub link C core (same files the firmware will build). No ESP-IDF needed.
CC ?= cc
test: ; @mkdir -p build && $(CC) -O1 -g -Wall -Wextra -o build/t_crypto t_crypto.c ../ab_crypto.c && $(CC) -O1 -g -Wall -Wextra -o build/t_link t_link.c ../ab_link.c ../ab_crypto.c && build/t_crypto && build/t_link
