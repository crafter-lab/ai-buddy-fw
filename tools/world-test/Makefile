A := ../../firmware/launcher/components/ai_buddy_apps
t_world: t_world.c stub_pets.c $(A)/ab_pokepet.c $(A)/ab_world.c
	cc -O1 -Wall -Ishim -I$(A) $^ -lm -o $@
	./t_world
clean:
	rm -f t_world
