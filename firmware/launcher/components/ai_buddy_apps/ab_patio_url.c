#include "ab_patio_feed.h"
#include <string.h>

static bool decimal(const char *p, const char *end, unsigned max, unsigned *out)
{
    if (p == end || (end - p > 1 && *p == '0')) {
        return false;
    }
    unsigned n = 0;
    while (p < end) {
        if (*p < '0' || *p > '9') {
            return false;
        }
        n = n * 10 + (*p++ - '0');
        if (n > max) {
            return false;
        }
    }
    *out = n;
    return true;
}

bool ab_patio_url_ok(const char *url)
{
    if (!url || strlen(url) >= AB_PATIO_URL_MAX) {
        return false;
    }
    bool tls = !strncmp(url, "https://", 8);
    if (!tls && strncmp(url, "http://", 7)) {
        return false;
    }
    const char *p = url + (tls ? 8 : 7);
    char host[AB_PATIO_URL_MAX];
    size_t n = 0, label = 0;
    bool numeric = true;
    while (*p && *p != ':' && *p != '/') {
        char c = *p++;
        if (c >= 'A' && c <= 'Z') {
            c += 'a' - 'A';
        }
        if (c == '.') {
            if (!label || host[n - 1] == '-') {
                return false;
            }
            label = 0;
        } else {
            if (c < '0' || c > '9') {
                if (!(c >= 'a' && c <= 'z') && !(label && c == '-')) {
                    return false;
                }
                numeric = false;
            }
            if (++label > 63) {
                return false;
            }
        }
        host[n++] = c;
    }
    if (!label || host[n - 1] == '-') {
        return false;
    }
    host[n] = 0;
    if (*p == ':') {
        const char *start = ++p;
        while (*p && *p != '/') {
            p++;
        }
        unsigned port;
        if (!decimal(start, p, 65535, &port) || !port) {
            return false;
        }
    }
    if (*p && strcmp(p, "/")) {
        return false;
    }
    if (!numeric) {
        return tls || (n > 6 && !strcmp(host + n - 6, ".local")) || (n > 7 && !strcmp(host + n - 7, ".ts.net"));
    }
    unsigned a[4];
    p = host;
    for (int i = 0; i < 4; i++) {
        const char *end = p + strcspn(p, ".");
        if (!decimal(p, end, 255, &a[i]) || ((*end == '.') != (i < 3))) {
            return false;
        }
        p = end + 1;
    }
    return tls || (a[3] && a[3] != 255 &&
                   (a[0] == 10 || (a[0] == 172 && a[1] >= 16 && a[1] <= 31) || (a[0] == 192 && a[1] == 168) ||
                    (a[0] == 100 && a[1] >= 64 && a[1] <= 127)));
}
