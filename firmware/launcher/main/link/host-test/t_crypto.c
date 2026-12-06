#include "../ab_crypto.h"
#include <stdio.h>
#include <string.h>
static void hx(const char *s, uint8_t *o, int n) { for (int i = 0; i < n; i++) sscanf(s + 2*i, "%2hhx", &o[i]); }
static int eq(const char *what, const uint8_t *a, const char *hex, int n) { uint8_t b[64]; hx(hex, b, n); int ok = !memcmp(a, b, n); printf("%s %s\n", ok ? "ok  " : "FAIL", what); return !ok; }
int main(void)
{
    int f = 0; uint8_t o[32], k[32], u[32];
    ab_sha256("abc", 3, o); f += eq("sha256 abc", o, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", 32);
    ab_sha256("", 0, o); f += eq("sha256 empty", o, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", 32);
    { char m[1000]; memset(m, 'a', sizeof m); ab_sha256_t c; ab_sha256_init(&c); for (int i = 0; i < 1000; i++) ab_sha256_update(&c, m, 1000); ab_sha256_final(&c, o);
      f += eq("sha256 1M a", o, "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0", 32); }
    { uint8_t key[20]; memset(key, 0x0b, 20); ab_hmac_sha256(key, 20, "Hi ", 3, "There", 5, NULL, 0, NULL, 0, o);
      f += eq("hmac rfc4231 #1", o, "b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7", 32); }
    { uint8_t key[131]; memset(key, 0xaa, 131); const char *m = "Test Using Larger Than Block-Size Key - Hash Key First";
      ab_hmac_sha256(key, 131, m, strlen(m), NULL, 0, NULL, 0, NULL, 0, o);
      f += eq("hmac rfc4231 #6", o, "60e431591ee0b67f0d8a26aacbf5b77f8e0bc6213728c5140546040f0ee37f54", 32); }
    hx("a546e36bf0527c9d3b16154b82465edd62144c0ac1fc5a18506a2244ba449ac4", k, 32);
    hx("e6db6867583030db3594c1a424b15f7c726624ec26b3353b10a903a6d0ab1c4c", u, 32);
    ab_x25519(o, k, u); f += eq("x25519 rfc7748 vec1", o, "c3da55379de9c6908e94ea4df28d084f32eccf03491c71f754b4075577a28552", 32);
    hx("77076d0a7318a57d3c16c17251b26645df4c2f87ebc0992ab177fba51db92c2a", k, 32);
    ab_x25519_base(o, k); f += eq("x25519 alice pub", o, "8520f0098930a754748b7ddcb43ef75a0dbf3a0d26381af4eba4a98eaa9b4e6a", 32);
    hx("5dab087e624a8a4b79e17f8b83800ee66f3bb1292618b6fd1c2f8b27ff88e0eb", u, 32);
    { uint8_t bp[32]; ab_x25519_base(bp, u); ab_x25519(o, k, bp);
      f += eq("x25519 shared", o, "4a5d9d5ba4ce2de1728e3bf480350f25e07e21c947d19e3376f09b3c1e161742", 32); }
    /* 1000 iterations of RFC 7748 iterative test */
    { uint8_t kk[32] = {9}, uu[32] = {9}, r[32];
      for (int i = 0; i < 1000; i++) { ab_x25519(r, kk, uu); memcpy(uu, kk, 32); memcpy(kk, r, 32); }
      f += eq("x25519 1000 iters", kk, "684cf59ba83309552800ef566f2f4d3c1c3887c49360e3875f2eb94d99532c51", 32); }
    printf(f ? "FAILED %d\n" : "all crypto tests passed\n", f);
    return f != 0;
}
