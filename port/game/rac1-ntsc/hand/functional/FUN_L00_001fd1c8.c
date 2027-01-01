/* This version's own since 2026-10-27: carried by port/trespasser/translator/match from the decompilation of
 * Ratchet & Clank (PAL), its former candidate nonmatching/functional/func_001F7E98.c (games/rac1),
 * functional C there, not matched. PAL's matched C for it computes on the VU0 in inline assembly,
 * which hostgen does not run, and PAL's port runs host C there (render_native.c); kept here as it
 * was carried.
 * Kind `same` in the version map (../../README.md): the two versions have the same instructions for it.
 * Names and addresses are this version's. Functional C, not matched C. */
/* functional: high (fcheck SAME on 3 real calls). corrected from nonmatching/functional/func_001F7E98.c (in place): retail's sqc2 stores all four lanes so dst[3] = a[3], which the C never wrote; added that store. A zero den divides to the largest number, as on the console. */

float FUN_L00_001fd1c8(float *dst, float *a, float *b, float *c) {
    float v4x = b[0] - a[0];
    float v4y = b[1] - a[1];
    float v4z = b[2] - a[2];
    float v5x = c[0] - a[0];
    float v5y = c[1] - a[1];
    float v5z = c[2] - a[2];
    /* The sums' third term goes in as 1 * term, as retail's vmaddbcz: not always the term itself. */
    float num = v4x * v5x + v4y * v5y + 1.0f * (v4z * v5z);
    float den = v4x * v4x + v4y * v4y + 1.0f * (v4z * v4z);
    float t = 0.0f + num / den; /* the largest number when den is 0, as every division on the EE */
    float tc = t;
    if (tc > 1.0f) {
        tc = 1.0f;
    }
    if (tc < 0.0f) {
        tc = 0.0f;
    }
    dst[0] = v4x * tc + a[0];
    dst[1] = v4y * tc + a[1];
    dst[2] = v4z * tc + a[2];
    dst[3] = a[3];
    return t;
}
