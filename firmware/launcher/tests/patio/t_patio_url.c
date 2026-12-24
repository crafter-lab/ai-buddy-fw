#include "ab_patio_feed.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    const char *yes[] = {AB_PATIO_DEFAULT_URL,   "https://buddy.example.net:7443", "https://8.8.8.8:65535/",
                         "https://intranet",     "http://192.168.1.42:7435",       "http://10.0.0.2",
                         "http://172.16.0.1",    "http://172.31.255.254",          "http://100.64.1.8",
                         "http://100.127.0.1:1", "http://mac.local:7435",          "http://hub.tailnet.ts.net",
                         "http://Hub.TS.NET/"};
    const char *no[] = {"",
                        "http://ai-buddy-patio.lovable.app",
                        "http://8.8.8.8",
                        "http://127.0.0.1",
                        "http://172.15.0.1",
                        "http://172.32.0.1",
                        "http://100.63.0.1",
                        "http://100.128.0.1",
                        "http://10.0.0.0",
                        "http://10.0.0.255",
                        "http://010.0.0.1",
                        "http://192.168.0.256",
                        "http://10.1",
                        "http://10.0.0.1.example.org",
                        "https://user:pw@x.local",
                        "http://mac.local@attacker.com",
                        "https://x?test",
                        "https://x#",
                        "https://x/api/device/feed",
                        "file://x",
                        "https://host\r\n",
                        "https://a b",
                        "https://",
                        "http://:1",
                        "https:///foo",
                        "https://x:",
                        "https://x:0",
                        "https://x:70000",
                        "https://x:+443",
                        "https://x:80:80",
                        "http://evil.ts.net.attacker.com",
                        "http://notlocal",
                        "http://ts.net",
                        "http://local",
                        "http://.local",
                        "http://a..local",
                        "http://-hub.local",
                        "http://hub-.local",
                        "http://x.local//",
                        "https://x\\y",
                        "https://x%20",
                        "https://999.0.0.1"};
    for (size_t i = 0; i < sizeof yes / sizeof *yes; i++) {
        assert(ab_patio_url_ok(yes[i]));
    }
    for (size_t i = 0; i < sizeof no / sizeof *no; i++) {
        assert(!ab_patio_url_ok(no[i]));
    }
    assert(!ab_patio_url_ok(NULL));
    char url[130];
    memset(url, 'a', sizeof url);
    memcpy(url, "https://", 8);
    url[67] = '.';
    url[127] = 0;
    assert(ab_patio_url_ok(url));
    url[127] = 'a';
    url[128] = 0;
    assert(!ab_patio_url_ok(url));
    puts("Patio origins: PASS");
}
