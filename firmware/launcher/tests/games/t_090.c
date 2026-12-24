/* Unit tests for 0.9.0 Online A/B OTA pure-C core (ab_ota_core.c). */
#include "ab_ota_core.h"
#include <stdio.h>
#include <string.h>

static int g_pass = 0, g_fail = 0;

#define CHECK(expr) do {     if (expr) { g_pass++; }     else { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr); g_fail++; } } while (0)

static void test_semver(void)
{
    ab_ota_ver_t v;
    CHECK(ab_ota_ver_parse("0.9.0", &v) && v.major == 0 && v.minor == 9 && v.patch == 0 && v.rev == 0 && !v.prerelease);
    CHECK(ab_ota_ver_parse("v0.8.9.1", &v) && v.major == 0 && v.minor == 8 && v.patch == 9 && v.rev == 1);
    CHECK(ab_ota_ver_parse("ai-buddy-launcher-0.9.0", &v) && v.major == 0 && v.minor == 9 && v.patch == 0);
    CHECK(ab_ota_ver_parse("1.2.3-rc.1", &v) && v.major == 1 && v.minor == 2 && v.patch == 3 && v.prerelease);
    CHECK(!ab_ota_ver_parse("", &v));
    CHECK(!ab_ota_ver_parse("0.9", &v));
    CHECK(!ab_ota_ver_parse("01.2.3", &v));
    CHECK(!ab_ota_ver_parse("0.9.0-", &v));
    CHECK(!ab_ota_ver_parse("0.9.0.1.2", &v));

    int c = 0;
    CHECK(ab_ota_ver_cmp_str("0.8.9.1", "0.9.0", &c) && c < 0);
    CHECK(ab_ota_ver_cmp_str("0.9.0", "0.8.9.1", &c) && c > 0);
    CHECK(ab_ota_ver_cmp_str("0.9.0", "0.9.0", &c) && c == 0);
    CHECK(ab_ota_ver_cmp_str("ai-buddy-launcher-0.9.0", "v0.9.0", &c) && c == 0);
    CHECK(ab_ota_ver_cmp_str("0.9.0", "0.9.1", &c) && c < 0);
    CHECK(ab_ota_ver_cmp_str("0.9.0", "0.10.0", &c) && c < 0);
    CHECK(ab_ota_ver_cmp_str("0.9.0-rc1", "0.9.0", &c) && c < 0);
    CHECK(ab_ota_ver_cmp_str("0.9.0", "0.9.0-rc1", &c) && c > 0);
    CHECK(!ab_ota_ver_cmp_str("bad", "0.9.0", &c));
}

static void test_sha256(void)
{
    const char *lo = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
    const char *hi = "0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF";
    const char *diff = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdee";
    CHECK(ab_ota_sha256_valid(lo));
    CHECK(ab_ota_sha256_valid(hi));
    CHECK(!ab_ota_sha256_valid("0123456789abcdef"));
    CHECK(!ab_ota_sha256_valid("g123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"));
    CHECK(!ab_ota_sha256_valid(NULL));
    CHECK(ab_ota_sha256_eq(lo, hi));
    CHECK(!ab_ota_sha256_eq(lo, diff));

    uint8_t digest[32];
    for (int i = 0; i < 32; i++) digest[i] = (uint8_t)i;
    char hex[65];
    CHECK(ab_ota_hex_encode(digest, hex, sizeof(hex)));
    CHECK(ab_ota_sha256_valid(hex));
    CHECK(strncmp(hex, "0001020304050607", 16) == 0);
    CHECK(!ab_ota_hex_encode(digest, hex, 64));
}

static void test_urls_and_origins(void)
{
    CHECK(ab_ota_url_valid("https://github.com/crafter-lab/ai-buddy-fw/releases/latest/download/manifest.json"));
    CHECK(ab_ota_url_valid("https://objects.githubusercontent.com/github-production-release-asset-2e65be/bin"));
    CHECK(ab_ota_url_valid("http://192.168.1.50:7435/api/device/ota/bin"));
    CHECK(ab_ota_url_valid("http://100.64.0.10:7435/api/device/ota/manifest"));
    CHECK(ab_ota_url_valid("http://10.0.0.5:7435/api/device/ota/bin"));
    CHECK(ab_ota_url_valid("http://macbook.local:7435/api/device/ota/bin"));
    CHECK(ab_ota_url_valid("http://desktop.taildf123c.ts.net:7435/api/device/ota/bin"));

    /* Reject public cleartext HTTP, userinfo, control chars, bad schemes */
    CHECK(!ab_ota_url_valid("http://example.com/fw.bin"));
    CHECK(!ab_ota_url_valid("http://8.8.8.8/fw.bin"));
    CHECK(!ab_ota_url_valid("ftp://192.168.1.50/fw.bin"));
    CHECK(!ab_ota_url_valid("https://user:pass@github.com/fw.bin"));
    CHECK(!ab_ota_url_valid("https://github.com/fw bin"));
    CHECK(!ab_ota_url_valid("http://192.168.1.255:7435/bin"));

    char resolved[AB_OTA_URL_MAX];
    CHECK(ab_ota_resolve_url("http://192.168.1.50:7435", "/api/device/ota/bin", resolved, sizeof(resolved)));
    CHECK(strcmp(resolved, "http://192.168.1.50:7435/api/device/ota/bin") == 0);
    CHECK(!ab_ota_resolve_url("http://192.168.1.50:7435", "//evil.com/bin", resolved, sizeof(resolved)));
    CHECK(ab_ota_resolve_url("http://192.168.1.50:7435", "https://github.com/a/b.bin", resolved, sizeof(resolved)));
    CHECK(strcmp(resolved, "https://github.com/a/b.bin") == 0);

    /* Same-origin Bearer token guard */
    CHECK(ab_ota_same_origin("http://192.168.1.50:7435/api/device/ota/bin", "http://192.168.1.50:7435"));
    CHECK(ab_ota_same_origin("https://GitHub.com:443/a", "https://github.com/b"));
    CHECK(!ab_ota_same_origin("http://192.168.1.50:7435/bin", "http://192.168.1.50:8080/bin"));
    CHECK(!ab_ota_same_origin("http://192.168.1.50:7435/bin", "https://192.168.1.50:7435/bin"));
    CHECK(!ab_ota_same_origin("http://192.168.1.50:7435/bin", "https://objects.githubusercontent.com/bin"));
}

static void test_manifest_and_preflight(void)
{
    const char *good =
        "{\"version\":\"0.9.1\",\"build_variant\":\"overlay\",\"size\":2213456,"
        "\"sha256\":\"997ADE46FA56EDC82E65189D54BABAA39EAC02CAD1B33358DF2720A478BBB85D\","
        "\"url\":\"/api/device/ota/bin\",\"notes\":\"Online A/B OTA\",\"extra\":{\"k\":[1,true,null]}}";
    ab_ota_manifest_t m;
    CHECK(ab_ota_manifest_parse(good, strlen(good), AB_OTA_SLOT_MAX_BYTES, &m));
    CHECK(strcmp(m.version, "0.9.1") == 0);
    CHECK(strcmp(m.build_variant, "overlay") == 0);
    CHECK(m.size == 2213456u);
    CHECK(strcmp(m.sha256, "997ade46fa56edc82e65189d54babaa39eac02cad1b33358df2720a478bbb85d") == 0);
    CHECK(strcmp(m.url, "/api/device/ota/bin") == 0);
    CHECK(strcmp(m.notes, "Online A/B OTA") == 0);

    /* Reject oversized, zero size, missing fields, bad sha, bad url, truncated */
    const char *oversized =
        "{\"version\":\"0.9.1\",\"size\":5000000,"
        "\"sha256\":\"997ade46fa56edc82e65189d54babaa39eac02cad1b33358df2720a478bbb85d\","
        "\"url\":\"/api/device/ota/bin\"}";
    CHECK(!ab_ota_manifest_parse(oversized, strlen(oversized), AB_OTA_SLOT_MAX_BYTES, &m));

    const char *zero_sz =
        "{\"version\":\"0.9.1\",\"size\":0,"
        "\"sha256\":\"997ade46fa56edc82e65189d54babaa39eac02cad1b33358df2720a478bbb85d\","
        "\"url\":\"/api/device/ota/bin\"}";
    CHECK(!ab_ota_manifest_parse(zero_sz, strlen(zero_sz), AB_OTA_SLOT_MAX_BYTES, &m));

    const char *bad_url =
        "{\"version\":\"0.9.1\",\"size\":1024,"
        "\"sha256\":\"997ade46fa56edc82e65189d54babaa39eac02cad1b33358df2720a478bbb85d\","
        "\"url\":\"http://evil.example.com/fw.bin\"}";
    CHECK(!ab_ota_manifest_parse(bad_url, strlen(bad_url), AB_OTA_SLOT_MAX_BYTES, &m));

    CHECK(!ab_ota_manifest_parse(good, strlen(good) - 5, AB_OTA_SLOT_MAX_BYTES, &m));

    /* Preflight checks */
    char err[64];
    const char *sha = "997ade46fa56edc82e65189d54babaa39eac02cad1b33358df2720a478bbb85d";
    CHECK(ab_ota_can_install(true, 60, false, 2213456u, AB_OTA_SLOT_MAX_BYTES, sha, err, sizeof(err)));
    CHECK(ab_ota_can_install(true, 10, true, 2213456u, AB_OTA_SLOT_MAX_BYTES, sha, err, sizeof(err)));
    CHECK(!ab_ota_can_install(false, 80, true, 2213456u, AB_OTA_SLOT_MAX_BYTES, sha, err, sizeof(err)));
    CHECK(!ab_ota_can_install(true, 15, false, 2213456u, AB_OTA_SLOT_MAX_BYTES, sha, err, sizeof(err)));
    CHECK(!ab_ota_can_install(true, -1, false, 2213456u, AB_OTA_SLOT_MAX_BYTES, sha, err, sizeof(err)));
    CHECK(ab_ota_can_install(true, -1, true, 2213456u, AB_OTA_SLOT_MAX_BYTES, sha, err, sizeof(err)));
    CHECK(!ab_ota_can_install(true, 80, true, AB_OTA_SLOT_MAX_BYTES + 1u, AB_OTA_SLOT_MAX_BYTES, sha, err, sizeof(err)));
    CHECK(!ab_ota_can_install(true, 80, true, 1024u, AB_OTA_SLOT_MAX_BYTES, "badsha", err, sizeof(err)));
}

int main(void)
{
    test_semver();
    test_sha256();
    test_urls_and_origins();
    test_manifest_and_preflight();
    printf("t_090: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
