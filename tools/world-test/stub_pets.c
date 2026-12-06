/* host stub of the ab_pets roster: one test pet with an 11-row body */
#include <string.h>
#include "ab_pets.h"
static const char ROW[] = "......XXXXXXXXXXXX......", EMPTY[] = "........................";
static const ab_pet_t k_pet = {"t", "Test"};
const ab_pet_t *ab_pet(int idx) { return idx == 0 ? &k_pet : NULL; }
const char *ab_pet_row(const ab_pet_t *p, ab_pet_expr_t ex, int row) { (void)p; (void)ex; return (row >= 10 && row <= 20) ? ROW : EMPTY; }
bool ab_pet_key_rgb(const ab_pet_t *p, char k, uint32_t *rgb) { (void)p; if (k != 'X') { return false; } *rgb = 0x204060; return true; }
