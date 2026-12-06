/* ai-buddy 0.5.9-d: Uso (vision sheet 15, our own UI). Ring > Uso opens it on lv_layer_sys.
 *   Swipe left / right: Total mensual -> Por agente -> Por proveedor. Tap on Por agente: choose an agent (bezel 24 degrees, stop
 *   at the ends), tap: detail (bezel = other agent). Swipe down goes back one level, then closes.
 *   Quota alerts (Aviso 90 %, Limite 100 %) and Sin hub are the sheet's proposal for phase 5: here they only exist as states the
 *   scenario can show. Every number is EXAMPLE data (no Hub, no provider keys on the device, #86). Coloured dots, no mascot art. */
#pragma once
#include <cstdint>
namespace ai_buddy::uso {
struct Agent { const char *name; uint32_t col; int pct; const char *cost; int share; const char *quota_es; const char *quota_en; const char *tok; int week; const char *via; };
int agent_count();
const Agent &agent(int i);
void open();          /* LVGL lock held */
void hide();
bool visible();
/* QEMU scenario helpers: view 0 total, 1 por agente, 2 por proveedor, 3 elegir agente, 4 detalle, 5 aviso 90 %, 6 limite 100 %, 7 sin hub */
void sim_view(int view, int agent);
}
