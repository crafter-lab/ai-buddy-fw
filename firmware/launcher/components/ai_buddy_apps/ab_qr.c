/* ai-buddy 0.6.9-a (#26): minimal clean-room QR Code Version 6-L (41x41) encoder.
 * ISO/IEC 18004 Version 6, EC Level L: 2 blocks x (68 data + 18 EC) = 172 codewords, alignment at (34,34). */
#include "ab_qr.h"
#include <string.h>

static uint8_t gf_mul(uint8_t a, uint8_t b)
{
    uint8_t r = 0;
    for (int i = 0; i < 8; i++) {
        if (b & 1u) { r ^= a; }
        const uint8_t hi = (uint8_t)(a & 0x80u);
        a <<= 1;
        if (hi) { a ^= 0x1Du; } /* x^8 + x^4 + x^3 + x^2 + 1 */
        b >>= 1;
    }
    return r;
}

static void rs_compute_ec18(const uint8_t *data, size_t len, uint8_t ec[18])
{
    /* Generator polynomial for degree 18 over GF(256): prod_{i=0..17} (x - alpha^i). */
    uint8_t gen[19];
    memset(gen, 0, sizeof gen);
    gen[0] = 1;
    uint8_t root = 1;
    for (int i = 0; i < 18; i++) {
        for (int j = i + 1; j > 0; j--) {
            gen[j] = (uint8_t)(gen[j] ^ gf_mul(gen[j - 1], root));
        }
        root = gf_mul(root, 2);
    }
    memset(ec, 0, 18);
    for (size_t i = 0; i < len; i++) {
        const uint8_t factor = (uint8_t)(data[i] ^ ec[0]);
        memmove(ec, ec + 1, 17);
        ec[17] = 0;
        for (int j = 0; j < 18; j++) {
            ec[j] = (uint8_t)(ec[j] ^ gf_mul(gen[j + 1], factor));
        }
    }
}

static void set_fn(uint8_t mod[AB_QR_SIZE][AB_QR_SIZE], uint8_t fn[AB_QR_SIZE][AB_QR_SIZE], int r, int c, int v)
{
    if (r >= 0 && r < AB_QR_SIZE && c >= 0 && c < AB_QR_SIZE) {
        mod[r][c] = (uint8_t)(v ? 1 : 0);
        fn[r][c] = 1;
    }
}

static void draw_finder(uint8_t mod[AB_QR_SIZE][AB_QR_SIZE], uint8_t fn[AB_QR_SIZE][AB_QR_SIZE], int r0, int c0)
{
    for (int dr = -1; dr <= 7; dr++) {
        for (int dc = -1; dc <= 7; dc++) {
            const int in = (dr >= 0 && dr <= 6 && dc >= 0 && dc <= 6);
            const int d = (dr > dc ? dr : dc);
            const int m = (dr < dc ? dr : dc);
            int dark = 0;
            if (in) {
                if (m == 0 || d == 6) { dark = 1; }
                else if (dr >= 2 && dr <= 4 && dc >= 2 && dc <= 4) { dark = 1; }
            }
            set_fn(mod, fn, r0 + dr, c0 + dc, dark);
        }
    }
}

static void draw_align(uint8_t mod[AB_QR_SIZE][AB_QR_SIZE], uint8_t fn[AB_QR_SIZE][AB_QR_SIZE], int cr, int cc)
{
    for (int dr = -2; dr <= 2; dr++) {
        for (int dc = -2; dc <= 2; dc++) {
            const int ar = dr < 0 ? -dr : dr, ac = dc < 0 ? -dc : dc;
            const int mx = ar > ac ? ar : ac;
            set_fn(mod, fn, cr + dr, cc + dc, (mx == 0 || mx == 2) ? 1 : 0);
        }
    }
}

int ab_qr_encode_v6l(const uint8_t *data, size_t len, ab_qr_t *out)
{
    if (!out || (!data && len > 0) || len > 134) { return 0; }
    memset(out, 0, sizeof *out);

    /* 1. Build 136 data codewords (byte mode 0100 + 8-bit length + bytes + terminator + pad 0xEC/0x11). */
    uint8_t dcw[136];
    memset(dcw, 0, sizeof dcw);
    size_t bit = 0;
    const uint32_t hdr = (0x4u << 8) | (uint32_t)len;
    for (int i = 11; i >= 0; i--) {
        if ((hdr >> i) & 1u) { dcw[bit >> 3] |= (uint8_t)(1u << (7 - (bit & 7))); }
        bit++;
    }
    for (size_t i = 0; i < len; i++) {
        for (int b = 7; b >= 0; b--) {
            if ((data[i] >> b) & 1u) { dcw[bit >> 3] |= (uint8_t)(1u << (7 - (bit & 7))); }
            bit++;
        }
    }
    /* Up to 4 zero terminator bits, then pad to byte boundary, then alternate 0xEC / 0x11. */
    size_t byte_pos = (bit + 4 + 7) >> 3;
    if (byte_pos > 136) { byte_pos = 136; }
    for (size_t i = byte_pos; i < 136; i++) {
        dcw[i] = ((i - byte_pos) & 1u) ? 0x11u : 0xECu;
    }

    /* 2. Compute RS(86,68) EC for the 2 blocks and interleave into 172 final codewords. */
    uint8_t ec0[18], ec1[18], cw[172];
    rs_compute_ec18(dcw, 68, ec0);
    rs_compute_ec18(dcw + 68, 68, ec1);
    size_t k = 0;
    for (int i = 0; i < 68; i++) { cw[k++] = dcw[i]; cw[k++] = dcw[68 + i]; }
    for (int i = 0; i < 18; i++) { cw[k++] = ec0[i]; cw[k++] = ec1[i]; }

    /* 3. Place function patterns (finders, separators, timing, single V6 alignment at (34,34), format reserve, dark module). */
    uint8_t fn[AB_QR_SIZE][AB_QR_SIZE];
    memset(fn, 0, sizeof fn);
    draw_finder(out->mod, fn, 0, 0);
    draw_finder(out->mod, fn, 0, AB_QR_SIZE - 7);
    draw_finder(out->mod, fn, AB_QR_SIZE - 7, 0);
    draw_align(out->mod, fn, 34, 34);
    for (int i = 8; i < AB_QR_SIZE - 8; i++) {
        set_fn(out->mod, fn, 6, i, (i & 1) == 0);
        set_fn(out->mod, fn, i, 6, (i & 1) == 0);
    }
    /* Format bits: EC Level L (01) + Mask 0 (000) -> 0x77C4 (bit 14 = MSB, bit 0 = LSB).
     * Exact ISO/IEC 18004 Figure 25 placement:
     * Copy 1 (top-left):
     *   bits 14..9 -> (8,0)..(8,5), bit 8 -> (8,7), bit 7 -> (8,8), bit 6 -> (7,8), bits 5..0 -> (5,8)..(0,8)
     * Copy 2 (split bottom-left & top-right):
     *   bits 14..8 -> (N-1,8)..(N-7,8), bits 7..0 -> (8,N-8)..(8,N-1) */
    static const uint16_t kFmt = 0x77C4u;
    static const uint8_t kF1R[15] = {8, 8, 8, 8, 8, 8, 8, 8, 7, 5, 4, 3, 2, 1, 0};
    static const uint8_t kF1C[15] = {0, 1, 2, 3, 4, 5, 7, 8, 8, 8, 8, 8, 8, 8, 8};
    for (int i = 0; i < 15; i++) {
        const int v = (int)((kFmt >> (14 - i)) & 1u);
        set_fn(out->mod, fn, kF1R[i], kF1C[i], v);
        if (i < 7) {
            set_fn(out->mod, fn, AB_QR_SIZE - 1 - i, 8, v);
        } else {
            set_fn(out->mod, fn, 8, AB_QR_SIZE - 15 + i, v);
        }
    }
    set_fn(out->mod, fn, 4 * 6 + 9, 8, 1); /* mandatory dark module at (33, 8) */

    /* 4. Place data + EC bits in zigzag pairs (right-to-left, skipping col 6) with Mask 0: (r + c) % 2 == 0. */
    size_t bi = 0;
    const size_t total_bits = 172u * 8u;
    int up = 1;
    for (int col = AB_QR_SIZE - 1; col > 0; col -= 2) {
        if (col == 6) { col--; }
        for (int step = 0; step < AB_QR_SIZE; step++) {
            const int r = up ? (AB_QR_SIZE - 1 - step) : step;
            for (int dc = 0; dc < 2; dc++) {
                const int c = col - dc;
                if (fn[r][c]) { continue; }
                int bitv = 0;
                if (bi < total_bits) {
                    bitv = (cw[bi >> 3] >> (7 - (bi & 7))) & 1;
                    bi++;
                }
                if (((r + c) & 1) == 0) { bitv ^= 1; } /* Mask 0 */
                out->mod[r][c] = (uint8_t)bitv;
            }
        }
        up = !up;
    }
    out->valid = 1;
    return 1;
}
