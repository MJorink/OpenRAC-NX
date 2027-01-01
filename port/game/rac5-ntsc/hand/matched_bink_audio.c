/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Bink's decoder of a block of sound (0x01EB2F30). The matching C packs the finished samples with
 * the console's operations on 128 bits, which the host's compiler does not read; here each sample
 * is cut to 16 bits by itself. The rest, with the macros and declarations above, is the matching C. */
static __inline__ short Sample(float value, float scale) {
    const int whole = value * scale;

    return whole < -0x8000 ? -0x8000 : whole > 0x7FFF ? 0x7FFF : whole;
}

unsigned int func_01EB2F30(
    unsigned int count,
    float scale,
    unsigned int channels,
    unsigned int flags,
    void* work,
    void* weights,
    short* samples,
    const unsigned char* input,
    unsigned int band_count,
    unsigned int* bands
) {
    float scales[25];
    VarBits stream;
    float values[4096];
    float* data;
    unsigned int channel;
    unsigned int i; /* packed number, then band, then sample */

    stream.start = (const unsigned int*)input;
    stream.cur = (const unsigned int*)input;
    stream.bitlen = 0;
    stream.bits = 0;

    if (flags & 1) {
        unsigned int skipped;

        GetBits(skipped, unsigned int, stream, 2, 3);
    }

    data = values;

    for (channel = 0; channel < channels; channel++) {
        GetFloat(data[0], stream);
        GetFloat(data[1], stream);

        for (i = 0; i < band_count; i++) {
            unsigned int index;

            GetBits(index, unsigned int, stream, 8, 255);
            scales[i] = D_01EFC250[index];
        }

        func_01EB2BD0(data, count, &stream, scales, bands);

        if (flags & 1) {
            ddct(count, 1, data, work, weights);
        } else {
            rdft(count, -1, data, work, weights);
        }

        data += count;
    }

    if (channels == 1) {
        for (i = 0; i < count; i++) {
            samples[i] = Sample(values[i], scale);
        }
    } else {
        for (i = 0; i < count; i++) {
            samples[2 * i] = Sample(values[i], scale);
            samples[2 * i + 1] = Sample(values[count + i], scale);
        }
    }

    stream.bitlen = 0;

    return (((const unsigned char*)stream.cur - (const unsigned char*)stream.start) * 8
            - stream.bitlen)
           / 8;
}
