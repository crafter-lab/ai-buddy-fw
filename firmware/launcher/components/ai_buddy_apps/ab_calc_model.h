/* ai-buddy 0.8.9: pure-C native calculator model (host-testable, zero LVGL/ESP-IDF deps). */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define AB_CALC_MAX_DIGITS 12
#define AB_CALC_DISP_MAX   20
#define AB_CALC_EXPR_MAX   48

typedef enum {
    AB_CALC_OP_NONE = 0,
    AB_CALC_OP_ADD,
    AB_CALC_OP_SUB,
    AB_CALC_OP_MUL,
    AB_CALC_OP_DIV,
} ab_calc_op_t;

typedef struct {
    double acc;
    double operand;
    ab_calc_op_t op;
    ab_calc_op_t last_op;
    char entry[AB_CALC_DISP_MAX];
    bool entering;
    bool has_acc;
    bool just_eval;
    bool error;
    char display[AB_CALC_DISP_MAX];
    char expr[AB_CALC_EXPR_MAX];
} ab_calc_t;

void ab_calc_init(ab_calc_t *c);
void ab_calc_clear(ab_calc_t *c);
void ab_calc_digit(ab_calc_t *c, char digit);
void ab_calc_dot(ab_calc_t *c);
void ab_calc_op(ab_calc_t *c, ab_calc_op_t op);
void ab_calc_equals(ab_calc_t *c);
void ab_calc_backspace(ab_calc_t *c);
void ab_calc_toggle_sign(ab_calc_t *c);
void ab_calc_percent(ab_calc_t *c);

/* Format a finite double cleanly for up to 12-char calculator display (strips trailing .0000). */
void ab_calc_format_number(double v, char *out, size_t out_sz);

#ifdef __cplusplus
}
#endif
