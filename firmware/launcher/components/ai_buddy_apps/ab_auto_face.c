/* ai-buddy 0.9.4: automatic watch face mapping (see ab_auto_face.h). Project code, no artwork. */
#include <string.h>
#include "ab_auto_face.h"
#include "ab_pets.h"

static bool same_id(const char *a, const char *b)
{
    if (!a || !b) { return false; }
    if (!strcmp(a, b)) { return true; }
    const bool a_mine = !strcmp(a, "mascota") || !strcmp(a, "theveller");
    const bool b_mine = !strcmp(b, "mascota") || !strcmp(b, "theveller");
    return a_mine && b_mine;
}

int ab_auto_face_pet_index(const char *id)
{
    if (!id || !id[0]) { return -1; }
    const int n = ab_pets_count();
    for (int i = 0; i < n; i++) {
        const ab_pet_t *p = ab_pet(i);
        if (p && same_id(p->id, id)) { return i; }
    }
    return -1;
}

int ab_auto_face_style_for_agent(const char *id)
{
    const int idx = ab_auto_face_pet_index(id);
    if (idx < 0) { return AB_AUTO_FACE_NONE; }
    /* The lock screen only accepts skins 3 + n with n < count - 1; the last stop is "Tu mascota" (style 2). */
    if (idx >= ab_pets_count() - 1 || idx == ab_pet_mine()) { return AB_AUTO_FACE_MINE; }
    return 3 + idx;
}
