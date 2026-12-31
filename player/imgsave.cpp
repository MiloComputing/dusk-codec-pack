// Dusk Player's Save Image writers. BMP as Windows writes it, PNG through
// zlib, and a small baseline JPEG encoder (4:4:4, the tables and Huffman
// codes of the JPEG standard's Annex K).
// Copyright (C) 2026 Milo Software. GPL v3 or later.
#include "imgsave.h"
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <vector>
#include <zlib.h>

typedef std::vector<BYTE> Bytes;

static void put16le(Bytes &b, unsigned v) { b.push_back((BYTE)v); b.push_back((BYTE)(v >> 8)); }
static void put32le(Bytes &b, unsigned long v) { put16le(b, v & 0xFFFF); put16le(b, (unsigned)(v >> 16)); }
static void put16be(Bytes &b, unsigned v) { b.push_back((BYTE)(v >> 8)); b.push_back((BYTE)v); }
static void put32be(Bytes &b, unsigned long v) { put16be(b, (unsigned)(v >> 16)); put16be(b, v & 0xFFFF); }

static BOOL write_file(const char *path, const Bytes &b)
{
    HANDLE f = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE)
        return FALSE;
    DWORD done = 0;
    BOOL ok = WriteFile(f, b.empty() ? NULL : &b[0], (DWORD)b.size(), &done, NULL) && done == b.size();
    CloseHandle(f);
    if (!ok)
        DeleteFileA(path);
    return ok;
}

// ---- BMP ----
static BOOL save_bmp(const char *path, const BYTE *rgb, int w, int h)
{
    DWORD stride = ((DWORD)w * 3 + 3) & ~3u, size = stride * h;
    Bytes b;
    b.reserve(54 + size);
    b.push_back('B');
    b.push_back('M');
    put32le(b, 54 + size);
    put32le(b, 0);
    put32le(b, 54);
    put32le(b, 40);
    put32le(b, w);
    put32le(b, h); // bottom-up
    put16le(b, 1);
    put16le(b, 24);
    put32le(b, BI_RGB);
    put32le(b, size);
    put32le(b, 2835); // 72 dpi
    put32le(b, 2835);
    put32le(b, 0);
    put32le(b, 0);
    for (int y = h - 1; y >= 0; y--)
    {
        const BYTE *s = rgb + (size_t)y * w * 3;
        for (int x = 0; x < w; x++, s += 3)
        {
            b.push_back(s[2]);
            b.push_back(s[1]);
            b.push_back(s[0]);
        }
        for (DWORD p = (DWORD)w * 3; p < stride; p++)
            b.push_back(0);
    }
    return write_file(path, b);
}

// ---- PNG ----
static void png_chunk(Bytes &b, const char *type, const Bytes &data)
{
    put32be(b, (unsigned long)data.size());
    size_t start = b.size();
    b.insert(b.end(), type, type + 4);
    b.insert(b.end(), data.begin(), data.end());
    uLong crc = crc32(0L, Z_NULL, 0);
    crc = crc32(crc, &b[start], (uInt)(b.size() - start));
    put32be(b, crc);
}

static BOOL save_png(const char *path, const BYTE *rgb, int w, int h)
{
    // each row: filter type 1 (difference to the pixel on the left)
    size_t rowLen = (size_t)w * 3 + 1;
    Bytes raw(rowLen * h);
    for (int y = 0; y < h; y++)
    {
        const BYTE *s = rgb + (size_t)y * w * 3;
        BYTE *d = &raw[rowLen * y];
        d[0] = 1;
        for (int i = 0; i < w * 3; i++)
            d[1 + i] = (BYTE)(s[i] - (i >= 3 ? s[i - 3] : 0));
    }
    uLongf zlen = compressBound((uLong)raw.size());
    Bytes z(zlen);
    if (compress2(&z[0], &zlen, &raw[0], (uLong)raw.size(), 6) != Z_OK)
        return FALSE;
    z.resize(zlen);
    Bytes b;
    static const BYTE sig[8] = {0x89, 'P', 'N', 'G', 13, 10, 26, 10};
    b.insert(b.end(), sig, sig + 8);
    Bytes ihdr;
    put32be(ihdr, w);
    put32be(ihdr, h);
    ihdr.push_back(8); // bit depth
    ihdr.push_back(2); // RGB
    ihdr.push_back(0);
    ihdr.push_back(0);
    ihdr.push_back(0);
    png_chunk(b, "IHDR", ihdr);
    png_chunk(b, "IDAT", z);
    png_chunk(b, "IEND", Bytes());
    return write_file(path, b);
}

// ---- JPEG ----
static const BYTE zigzag[64] = {0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,
                                12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6,  7,  14, 21, 28,
                                35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
                                58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};
// Annex K.1, in natural (row by row) order
static const BYTE qlum[64] = {16, 11, 10, 16, 24,  40,  51,  61,  12, 12, 14, 19, 26,  58,  60,  55,
                              14, 13, 16, 24, 40,  57,  69,  56,  14, 17, 22, 29, 51,  87,  80,  62,
                              18, 22, 37, 56, 68,  109, 103, 77,  24, 35, 55, 64, 81,  104, 113, 92,
                              49, 64, 78, 87, 103, 121, 120, 101, 72, 92, 95, 98, 112, 100, 103, 99};
static const BYTE qchr[64] = {17, 18, 24, 47, 99, 99, 99, 99, 18, 21, 26, 66, 99, 99, 99, 99,
                              24, 26, 56, 99, 99, 99, 99, 99, 47, 66, 99, 99, 99, 99, 99, 99,
                              99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99,
                              99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99};
// Annex K.3: number of codes of each length 1..16, then the values
static const BYTE dcLumBits[16] = {0, 1, 5, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0};
static const BYTE dcLumVal[12] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
static const BYTE dcChrBits[16] = {0, 3, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0};
static const BYTE dcChrVal[12] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
static const BYTE acLumBits[16] = {0, 2, 1, 3, 3, 2, 4, 3, 5, 5, 4, 4, 0, 0, 1, 0x7d};
static const BYTE acLumVal[162] = {
    0x01, 0x02, 0x03, 0x00, 0x04, 0x11, 0x05, 0x12, 0x21, 0x31, 0x41, 0x06, 0x13, 0x51, 0x61, 0x07, 0x22, 0x71, 0x14,
    0x32, 0x81, 0x91, 0xa1, 0x08, 0x23, 0x42, 0xb1, 0xc1, 0x15, 0x52, 0xd1, 0xf0, 0x24, 0x33, 0x62, 0x72, 0x82, 0x09,
    0x0a, 0x16, 0x17, 0x18, 0x19, 0x1a, 0x25, 0x26, 0x27, 0x28, 0x29, 0x2a, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3a,
    0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49, 0x4a, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5a, 0x63, 0x64, 0x65,
    0x66, 0x67, 0x68, 0x69, 0x6a, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7a, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88,
    0x89, 0x8a, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9a, 0xa2, 0xa3, 0xa4, 0xa5, 0xa6, 0xa7, 0xa8, 0xa9,
    0xaa, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba, 0xc2, 0xc3, 0xc4, 0xc5, 0xc6, 0xc7, 0xc8, 0xc9, 0xca,
    0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xda, 0xe1, 0xe2, 0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0xea,
    0xf1, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8, 0xf9, 0xfa};
static const BYTE acChrBits[16] = {0, 2, 1, 2, 4, 4, 3, 4, 7, 5, 4, 4, 0, 1, 2, 0x77};
static const BYTE acChrVal[162] = {
    0x00, 0x01, 0x02, 0x03, 0x11, 0x04, 0x05, 0x21, 0x31, 0x06, 0x12, 0x41, 0x51, 0x07, 0x61, 0x71, 0x13, 0x22, 0x32,
    0x81, 0x08, 0x14, 0x42, 0x91, 0xa1, 0xb1, 0xc1, 0x09, 0x23, 0x33, 0x52, 0xf0, 0x15, 0x62, 0x72, 0xd1, 0x0a, 0x16,
    0x24, 0x34, 0xe1, 0x25, 0xf1, 0x17, 0x18, 0x19, 0x1a, 0x26, 0x27, 0x28, 0x29, 0x2a, 0x35, 0x36, 0x37, 0x38, 0x39,
    0x3a, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49, 0x4a, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5a, 0x63, 0x64,
    0x65, 0x66, 0x67, 0x68, 0x69, 0x6a, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7a, 0x82, 0x83, 0x84, 0x85, 0x86,
    0x87, 0x88, 0x89, 0x8a, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9a, 0xa2, 0xa3, 0xa4, 0xa5, 0xa6, 0xa7,
    0xa8, 0xa9, 0xaa, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba, 0xc2, 0xc3, 0xc4, 0xc5, 0xc6, 0xc7, 0xc8,
    0xc9, 0xca, 0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xda, 0xe2, 0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9,
    0xea, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8, 0xf9, 0xfa};

struct Huff
{
    unsigned short code[256];
    BYTE len[256];
};

// canonical codes from the bit counts (Annex C)
static void build_huff(Huff &h, const BYTE *bits, const BYTE *vals)
{
    memset(&h, 0, sizeof h);
    unsigned code = 0;
    int k = 0;
    for (int l = 1; l <= 16; l++)
    {
        for (int i = 0; i < bits[l - 1]; i++, k++)
        {
            h.code[vals[k]] = (unsigned short)code++;
            h.len[vals[k]] = (BYTE)l;
        }
        code <<= 1;
    }
}

struct BitWriter
{
    Bytes &out;
    unsigned long acc;
    int n;
    BitWriter(Bytes &o) : out(o), acc(0), n(0) {}
    void put(unsigned v, int len)
    {
        for (int i = len - 1; i >= 0; i--)
        {
            acc = (acc << 1) | ((v >> i) & 1);
            if (++n == 8)
            {
                out.push_back((BYTE)acc);
                if ((BYTE)acc == 0xFF)
                    out.push_back(0); // byte stuffing
                acc = 0;
                n = 0;
            }
        }
    }
    void flush()
    {
        while (n)
            put(1, 1); // pad with ones
    }
};

static int category(int v)
{
    if (v < 0)
        v = -v;
    int c = 0;
    while (v)
    {
        c++;
        v >>= 1;
    }
    return c;
}

static void put_value(BitWriter &bw, int v, int cat)
{
    // negative values: the low bits of v - 1
    bw.put(v >= 0 ? (unsigned)v : (unsigned)(v - 1) & ((1u << cat) - 1), cat);
}

static void fdct(const float *in, float *out)
{
    static float c[8][8];
    static bool init;
    if (!init)
    {
        for (int u = 0; u < 8; u++)
            for (int x = 0; x < 8; x++)
                c[u][x] = (float)((u == 0 ? sqrt(0.125) : 0.5) * cos((2 * x + 1) * u * 3.14159265358979 / 16));
        init = true;
    }
    float tmp[64];
    for (int y = 0; y < 8; y++) // rows
        for (int u = 0; u < 8; u++)
        {
            float s = 0;
            for (int x = 0; x < 8; x++)
                s += c[u][x] * in[y * 8 + x];
            tmp[y * 8 + u] = s;
        }
    for (int u = 0; u < 8; u++) // columns
        for (int v = 0; v < 8; v++)
        {
            float s = 0;
            for (int y = 0; y < 8; y++)
                s += c[v][y] * tmp[y * 8 + u];
            out[v * 8 + u] = s;
        }
}

static void encode_block(BitWriter &bw, const float *blk, const int *q, int &prevDC, const Huff &dc, const Huff &ac)
{
    float f[64];
    fdct(blk, f);
    int z[64];
    for (int i = 0; i < 64; i++)
    {
        float v = f[zigzag[i]] / q[zigzag[i]];
        z[i] = (int)(v < 0 ? v - 0.5f : v + 0.5f);
    }
    int diff = z[0] - prevDC;
    prevDC = z[0];
    int cat = category(diff);
    bw.put(dc.code[cat], dc.len[cat]);
    put_value(bw, diff, cat);
    int run = 0;
    for (int i = 1; i < 64; i++)
    {
        if (!z[i])
        {
            run++;
            continue;
        }
        while (run > 15)
        {
            bw.put(ac.code[0xF0], ac.len[0xF0]); // 16 zeros
            run -= 16;
        }
        cat = category(z[i]);
        int sym = (run << 4) | cat;
        bw.put(ac.code[sym], ac.len[sym]);
        put_value(bw, z[i], cat);
        run = 0;
    }
    if (run)
        bw.put(ac.code[0x00], ac.len[0x00]); // end of block
}

static void put_dht(Bytes &b, int cls, int id, const BYTE *bits, const BYTE *vals, int nvals)
{
    b.push_back((BYTE)((cls << 4) | id));
    b.insert(b.end(), bits, bits + 16);
    b.insert(b.end(), vals, vals + nvals);
}

static BOOL save_jpg(const char *path, const BYTE *rgb, int w, int h, int quality)
{
    if (quality < 1)
        quality = 1;
    if (quality > 100)
        quality = 100;
    int scale = quality < 50 ? 5000 / quality : 200 - quality * 2; // libjpeg's scaling
    int ql[64], qc[64];
    for (int i = 0; i < 64; i++)
    {
        int a = (qlum[i] * scale + 50) / 100, c = (qchr[i] * scale + 50) / 100;
        ql[i] = a < 1 ? 1 : a > 255 ? 255 : a;
        qc[i] = c < 1 ? 1 : c > 255 ? 255 : c;
    }
    Huff dcL, acL, dcC, acC;
    build_huff(dcL, dcLumBits, dcLumVal);
    build_huff(acL, acLumBits, acLumVal);
    build_huff(dcC, dcChrBits, dcChrVal);
    build_huff(acC, acChrBits, acChrVal);

    Bytes b;
    b.reserve((size_t)w * h);
    static const BYTE soi_app0[] = {0xFF, 0xD8, 0xFF, 0xE0, 0, 16, 'J', 'F', 'I', 'F', 0, 1, 1, 0, 0, 1, 0, 1, 0, 0};
    b.insert(b.end(), soi_app0, soi_app0 + sizeof soi_app0);
    // DQT: both tables, in zigzag order
    b.push_back(0xFF);
    b.push_back(0xDB);
    put16be(b, 2 + 2 * 65);
    b.push_back(0);
    for (int i = 0; i < 64; i++)
        b.push_back((BYTE)ql[zigzag[i]]);
    b.push_back(1);
    for (int i = 0; i < 64; i++)
        b.push_back((BYTE)qc[zigzag[i]]);
    // SOF0: 8 bit, h x w, 3 components, no subsampling
    static const BYTE sof_tail[] = {3, 1, 0x11, 0, 2, 0x11, 1, 3, 0x11, 1};
    b.push_back(0xFF);
    b.push_back(0xC0);
    put16be(b, 8 + 3 * 3);
    b.push_back(8);
    put16be(b, h);
    put16be(b, w);
    b.insert(b.end(), sof_tail, sof_tail + sizeof sof_tail);
    // DHT
    Bytes dht;
    put_dht(dht, 0, 0, dcLumBits, dcLumVal, 12);
    put_dht(dht, 1, 0, acLumBits, acLumVal, 162);
    put_dht(dht, 0, 1, dcChrBits, dcChrVal, 12);
    put_dht(dht, 1, 1, acChrBits, acChrVal, 162);
    b.push_back(0xFF);
    b.push_back(0xC4);
    put16be(b, 2 + (unsigned)dht.size());
    b.insert(b.end(), dht.begin(), dht.end());
    // SOS
    static const BYTE sos[] = {0xFF, 0xDA, 0, 12, 3, 1, 0x00, 2, 0x11, 3, 0x11, 0, 63, 0};
    b.insert(b.end(), sos, sos + sizeof sos);

    BitWriter bw(b);
    int dcY = 0, dcCb = 0, dcCr = 0;
    float Y[64], Cb[64], Cr[64];
    for (int by = 0; by < h; by += 8)
        for (int bx = 0; bx < w; bx += 8)
        {
            for (int y = 0; y < 8; y++)
                for (int x = 0; x < 8; x++)
                {
                    // edges: repeat the last row and column
                    int sx = bx + x < w ? bx + x : w - 1, sy = by + y < h ? by + y : h - 1;
                    const BYTE *p = rgb + ((size_t)sy * w + sx) * 3;
                    float r = p[0], g = p[1], bl = p[2];
                    Y[y * 8 + x] = 0.299f * r + 0.587f * g + 0.114f * bl - 128;
                    Cb[y * 8 + x] = -0.168736f * r - 0.331264f * g + 0.5f * bl;
                    Cr[y * 8 + x] = 0.5f * r - 0.418688f * g - 0.081312f * bl;
                }
            encode_block(bw, Y, ql, dcY, dcL, acL);
            encode_block(bw, Cb, qc, dcCb, dcC, acC);
            encode_block(bw, Cr, qc, dcCr, dcC, acC);
        }
    bw.flush();
    b.push_back(0xFF);
    b.push_back(0xD9);
    return write_file(path, b);
}

BOOL save_image(const char *path, const BYTE *rgb, int w, int h, int type, int quality)
{
    if (!rgb || w <= 0 || h <= 0)
        return FALSE;
    switch (type)
    {
    case IMG_PNG: return save_png(path, rgb, w, h);
    case IMG_JPG: return save_jpg(path, rgb, w, h, quality);
    default: return save_bmp(path, rgb, w, h);
    }
}
