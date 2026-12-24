/* ai-buddy 0.8.9: pure-C native calculator model. Project code. */
#include "ab_calc_model.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const double kMaxAbs = 999999999999.0; /* 1e12 - 1 */

static const char *op_sym(ab_calc_op_t op)
{
    switch (op) {
    case AB_CALC_OP_ADD: return "+";
    case AB_CALC_OP_SUB: return "-";
    case AB_CALC_OP_MUL: return "x";
    case AB_CALC_OP_DIV: return "/";
    default: return "";
    }
}

void ab_calc_format_number(double v, char *out, size_t out_sz)
{
    if (!out || out_sz == 0) { return; }
    if (!isfinite(v)) {
        snprintf(out, out_sz, "Error");
        return;
    }
    if (fabs(v) < 1e-12) { v = 0.0; }
    if (fabs(v) > kMaxAbs || (v != 0.0 && fabs(v) < 1e-7)) {
        snprintf(out, out_sz, "%.6g", v);
        return;
    }
    char buf[32];
    snprintf(buf, sizeof(buf), "%.10f", v);
    char *dot = strchr(buf, '.');
    if (dot) {
        char *end = buf + strlen(buf) - 1;
        while (end > dot && *end == '0') { *end-- = '\0'; }
        if (end == dot) { *end = '\0'; }
    }
    if (strcmp(buf, "-0") == 0) { strcpy(buf, "0"); }
    /* Trim fractional digits if total length exceeds 12 characters. */
    if (strlen(buf) > AB_CALC_MAX_DIGITS) {
        dot = strchr(buf, '.');
        if (dot && (size_t)(dot - buf) < AB_CALC_MAX_DIGITS) {
            buf[AB_CALC_MAX_DIGITS] = '\0';
            char *end = buf + strlen(buf) - 1;
            while (end > dot && *end == '0') { *end-- = '\0'; }
            if (end == dot) { *end = '\0'; }
        } else {
            snprintf(buf, sizeof(buf), "%.6g", v);
        }
    }
    snprintf(out, out_sz, "%s", buf);
}

static int count_digits(const char *s)
{
    int n = 0;
    for (; *s; s++) {
        if (*s >= '0' && *s <= '9') { n++; }
    }
    return n;
}

static void sync_display(ab_calc_t *c)
{
    if (c->error) {
        snprintf(c->display, sizeof(c->display), "Error");
        return;
    }
    if (c->entering) {
        snprintf(c->display, sizeof(c->display), "%s", c->entry[0] ? c->entry : "0");
    } else {
        ab_calc_format_number(c->acc, c->display, sizeof(c->display));
    }
}

static bool eval_binary(double a, double b, ab_calc_op_t op, double *out)
{
    double r = a;
    switch (op) {
    case AB_CALC_OP_ADD: r = a + b; break;
    case AB_CALC_OP_SUB: r = a - b; break;
    case AB_CALC_OP_MUL: r = a * b; break;
    case AB_CALC_OP_DIV:
        if (fabs(b) < 1e-15) { return false; }
        r = a / b;
        break;
    default:
        r = b;
        break;
    }
    if (!isfinite(r) || fabs(r) > 1e15) { return false; }
    if (fabs(r) < 1e-12) { r = 0.0; }
    *out = r;
    return true;
}

void ab_calc_init(ab_calc_t *c)
{
    if (!c) { return; }
    memset(c, 0, sizeof(*c));
    strcpy(c->entry, "0");
    strcpy(c->display, "0");
}

void ab_calc_clear(ab_calc_t *c)
{
    ab_calc_init(c);
}

void ab_calc_digit(ab_calc_t *c, char digit)
{
    if (!c || digit < '0' || digit > '9') { return; }
    if (c->error) { ab_calc_init(c); }
    if (!c->entering) {
        if (c->just_eval && c->op == AB_CALC_OP_NONE) {
            c->has_acc = false;
            c->expr[0] = '\0';
        }
        c->just_eval = false;
        c->entering = true;
        c->entry[0] = digit;
        c->entry[1] = '\0';
        sync_display(c);
        return;
    }
    if (count_digits(c->entry) >= AB_CALC_MAX_DIGITS) { return; }
    size_t len = strlen(c->entry);
    if (len == 1 && c->entry[0] == '0') {
        c->entry[0] = digit;
    } else if (len == 2 && c->entry[0] == '-' && c->entry[1] == '0') {
        c->entry[1] = digit;
    } else if (len + 1 < sizeof(c->entry)) {
        c->entry[len] = digit;
        c->entry[len + 1] = '\0';
    }
    sync_display(c);
}

void ab_calc_dot(ab_calc_t *c)
{
    if (!c) { return; }
    if (c->error) { ab_calc_init(c); }
    if (!c->entering) {
        if (c->just_eval && c->op == AB_CALC_OP_NONE) {
            c->has_acc = false;
            c->expr[0] = '\0';
        }
        c->just_eval = false;
        c->entering = true;
        strcpy(c->entry, "0.");
        sync_display(c);
        return;
    }
    if (strchr(c->entry, '.')) { return; }
    size_t len = strlen(c->entry);
    if (len + 1 < sizeof(c->entry)) {
        c->entry[len] = '.';
        c->entry[len + 1] = '\0';
    }
    sync_display(c);
}

void ab_calc_op(ab_calc_t *c, ab_calc_op_t op)
{
    if (!c || op == AB_CALC_OP_NONE) { return; }
    if (c->error) { ab_calc_init(c); }
    c->just_eval = false;

    if (c->entering) {
        double v = strtod(c->entry, NULL);
        if (c->has_acc && c->op != AB_CALC_OP_NONE) {
            double res = 0.0;
            if (!eval_binary(c->acc, v, c->op, &res)) {
                c->error = true;
                c->entering = false;
                c->op = AB_CALC_OP_NONE;
                snprintf(c->expr, sizeof(c->expr), "Error");
                sync_display(c);
                return;
            }
            c->acc = res;
        } else {
            c->acc = v;
            c->has_acc = true;
        }
        c->entering = false;
    } else if (!c->has_acc) {
        c->acc = 0.0;
        c->has_acc = true;
    }

    c->op = op;
    char acc_s[AB_CALC_DISP_MAX];
    ab_calc_format_number(c->acc, acc_s, sizeof(acc_s));
    snprintf(c->expr, sizeof(c->expr), "%s %s", acc_s, op_sym(op));
    sync_display(c);
}

void ab_calc_equals(ab_calc_t *c)
{
    if (!c) { return; }
    if (c->error) { ab_calc_init(c); return; }

    ab_calc_op_t use_op = c->op;
    double rhs = 0.0;
    if (use_op != AB_CALC_OP_NONE) {
        rhs = c->entering ? strtod(c->entry, NULL) : c->acc;
        c->operand = rhs;
        c->last_op = use_op;
    } else if (c->just_eval && c->last_op != AB_CALC_OP_NONE) {
        use_op = c->last_op;
        rhs = c->operand;
    } else {
        if (c->entering) {
            c->acc = strtod(c->entry, NULL);
            c->has_acc = true;
            c->entering = false;
        }
        c->just_eval = true;
        sync_display(c);
        return;
    }

    char lhs_s[AB_CALC_DISP_MAX], rhs_s[AB_CALC_DISP_MAX];
    ab_calc_format_number(c->acc, lhs_s, sizeof(lhs_s));
    ab_calc_format_number(rhs, rhs_s, sizeof(rhs_s));

    double res = 0.0;
    if (!eval_binary(c->acc, rhs, use_op, &res)) {
        c->error = true;
        c->entering = false;
        c->op = AB_CALC_OP_NONE;
        c->last_op = AB_CALC_OP_NONE;
        snprintf(c->expr, sizeof(c->expr), "%s %s %s", lhs_s, op_sym(use_op), rhs_s);
        sync_display(c);
        return;
    }

    c->acc = res;
    c->has_acc = true;
    c->entering = false;
    c->op = AB_CALC_OP_NONE;
    c->just_eval = true;
    snprintf(c->expr, sizeof(c->expr), "%s %s %s =", lhs_s, op_sym(use_op), rhs_s);
    sync_display(c);
}

void ab_calc_backspace(ab_calc_t *c)
{
    if (!c) { return; }
    if (c->error) { ab_calc_init(c); return; }
    if (!c->entering) { return; }
    size_t len = strlen(c->entry);
    if (len <= 1 || (len == 2 && c->entry[0] == '-')) {
        strcpy(c->entry, "0");
    } else {
        c->entry[len - 1] = '\0';
    }
    sync_display(c);
}

void ab_calc_toggle_sign(ab_calc_t *c)
{
    if (!c) { return; }
    if (c->error) { ab_calc_init(c); return; }
    if (c->entering) {
        if (strcmp(c->entry, "0") == 0 || strcmp(c->entry, "0.") == 0) { return; }
        if (c->entry[0] == '-') {
            memmove(c->entry, c->entry + 1, strlen(c->entry));
        } else if (strlen(c->entry) + 1 < sizeof(c->entry)) {
            memmove(c->entry + 1, c->entry, strlen(c->entry) + 1);
            c->entry[0] = '-';
        }
    } else {
        if (c->acc != 0.0) { c->acc = -c->acc; }
    }
    sync_display(c);
}

void ab_calc_percent(ab_calc_t *c)
{
    if (!c) { return; }
    if (c->error) { ab_calc_init(c); return; }
    if (c->entering) {
        double v = strtod(c->entry, NULL);
        if (c->has_acc && (c->op == AB_CALC_OP_ADD || c->op == AB_CALC_OP_SUB)) {
            v = c->acc * (v / 100.0);
        } else {
            v = v / 100.0;
        }
        ab_calc_format_number(v, c->entry, sizeof(c->entry));
    } else {
        c->acc = c->acc / 100.0;
        if (fabs(c->acc) < 1e-12) { c->acc = 0.0; }
    }
    sync_display(c);
}
