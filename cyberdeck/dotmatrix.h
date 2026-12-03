#pragma once

#include <math.h>

#define DM_PERIOD   867.0f

#define DM_AA_PX    1.3f

typedef struct {
    float freq;
    float blotScale;
    float gamma;
    float bias;
} DmParams;

static inline float dmMod289(float x) {
    return x - floorf(x * (1.0f / 289.0f)) * 289.0f;
}

static inline void dmMod289v(const float in[4], float out[4]) {
    for (int i = 0; i < 4; i++) out[i] = dmMod289(in[i]);
}

static inline void dmPermute(const float in[4], float out[4]) {
    const float t[4] = { in[0] * 34.0f + 1.0f, in[1] * 34.0f + 1.0f,
                         in[2] * 34.0f + 1.0f, in[3] * 34.0f + 1.0f };
    float p[4];
    for (int i = 0; i < 4; i++) p[i] = t[i] * in[i];
    dmMod289v(p, out);
}

static inline void dmTaylorInvSqrt(const float in[4], float out[4]) {
    for (int i = 0; i < 4; i++)
        out[i] = 1.79284291400159f - 0.85373472095314f * in[i];
}

static inline float dmSnoise3(float vx, float vy, float vz) {

    const float Cx = 1.0f / 6.0f, Cy = 1.0f / 3.0f;
    const float Dx = 0.0f, Dy = 0.5f, Dz = 1.0f, Dw = 2.0f;

    const float d0 = (vx + vy + vz) * Cy;
    const float fx = floorf(vx + d0), fy = floorf(vy + d0), fz = floorf(vz + d0);
    const float g0 = (fx + fy + fz) * Cx;
    const float x0x = vx - fx + g0, x0y = vy - fy + g0, x0z = vz - fz + g0;

    const float gx = x0y < x0x ? 1.0f : 0.0f;
    const float gy = x0z < x0y ? 1.0f : 0.0f;
    const float gz = x0x < x0z ? 1.0f : 0.0f;
    const float lx = 1.0f - gx, ly = 1.0f - gy, lz = 1.0f - gz;

    const float i1x = gx < lz ? gx : lz;
    const float i1y = gy < lx ? gy : lx;
    const float i1z = gz < ly ? gz : ly;
    const float i2x = gx > lz ? gx : lz;
    const float i2y = gy > lx ? gy : lx;
    const float i2z = gz > ly ? gz : ly;

    const float x1x = x0x - i1x + Cx, x1y = x0y - i1y + Cx, x1z = x0z - i1z + Cx;
    const float x2x = x0x - i2x + Cy, x2y = x0y - i2y + Cy, x2z = x0z - i2z + Cy;
    const float x3x = x0x - Dy, x3y = x0y - Dy, x3z = x0z - Dy;

    const float ix = dmMod289(fx), iy = dmMod289(fy), iz = dmMod289(fz);

    float a[4] = { iz + 0.0f, iz + i1z, iz + i2z, iz + 1.0f };
    float t[4];
    dmPermute(a, t);
    a[0] = t[0] + iy + 0.0f;  a[1] = t[1] + iy + i1y;
    a[2] = t[2] + iy + i2y;   a[3] = t[3] + iy + 1.0f;
    dmPermute(a, t);
    a[0] = t[0] + ix + 0.0f;  a[1] = t[1] + ix + i1x;
    a[2] = t[2] + ix + i2x;   a[3] = t[3] + ix + 1.0f;
    float p[4];
    dmPermute(a, p);

    const float n_ = 0.142857142857f;
    const float nsx = n_ * Dw - Dx;
    const float nsy = n_ * Dy - Dz;
    const float nsz = n_ * Dz - Dx;

    float jx[4], x_[4], y_[4], xx[4], yy[4], hh[4];
    for (int i = 0; i < 4; i++) {
        jx[i]  = p[i] - 49.0f * floorf(p[i] * nsz * nsz);
        x_[i]  = floorf(jx[i] * nsz);
        y_[i]  = floorf(jx[i] - 7.0f * x_[i]);
        xx[i]  = x_[i] * nsx + nsy;
        yy[i]  = y_[i] * nsx + nsy;
        hh[i]  = 1.0f - fabsf(xx[i]) - fabsf(yy[i]);
    }

    const float b0[4] = { xx[0], xx[1], yy[0], yy[1] };
    const float b1[4] = { xx[2], xx[3], yy[2], yy[3] };

    float s0[4], s1[4], sh[4];
    for (int i = 0; i < 4; i++) {
        s0[i] = floorf(b0[i]) * 2.0f + 1.0f;
        s1[i] = floorf(b1[i]) * 2.0f + 1.0f;
        sh[i] = -(hh[i] <= 0.0f ? 1.0f : 0.0f);
    }

    const int o[4] = { 0, 2, 1, 3 };
    float a0[4], a1[4];
    for (int i = 0; i < 4; i++) {
        a0[i] = b0[o[i]] + s0[o[i]] * sh[o[i] == 0 ? 0 : (o[i] == 2 ? 0 : 1)];
        a1[i] = b1[o[i]] + s1[o[i]] * sh[o[i] == 0 ? 2 : (o[i] == 2 ? 2 : 3)];
    }

    const float p0x = a0[0], p0y = a0[1], p0z = hh[0];
    const float p1x = a0[2], p1y = a0[3], p1z = hh[1];
    const float p2x = a1[0], p2y = a1[1], p2z = hh[2];
    const float p3x = a1[2], p3y = a1[3], p3z = hh[3];

    const float nrm[4] = { p0x * p0x + p0y * p0y + p0z * p0z,
                           p1x * p1x + p1y * p1y + p1z * p1z,
                           p2x * p2x + p2y * p2y + p2z * p2z,
                           p3x * p3x + p3y * p3y + p3z * p3z };
    float norm[4];
    dmTaylorInvSqrt(nrm, norm);

    const float P0x = p0x * norm[0], P0y = p0y * norm[0], P0z = p0z * norm[0];
    const float P1x = p1x * norm[1], P1y = p1y * norm[1], P1z = p1z * norm[1];
    const float P2x = p2x * norm[2], P2y = p2y * norm[2], P2z = p2z * norm[2];
    const float P3x = p3x * norm[3], P3y = p3y * norm[3], P3z = p3z * norm[3];

    const float m0 = 0.6f - (x0x * x0x + x0y * x0y + x0z * x0z);
    const float m1 = 0.6f - (x1x * x1x + x1y * x1y + x1z * x1z);
    const float m2 = 0.6f - (x2x * x2x + x2y * x2y + x2z * x2z);
    const float m3 = 0.6f - (x3x * x3x + x3y * x3y + x3z * x3z);
    const float M0 = m0 > 0.0f ? m0 * m0 : 0.0f;
    const float M1 = m1 > 0.0f ? m1 * m1 : 0.0f;
    const float M2 = m2 > 0.0f ? m2 * m2 : 0.0f;
    const float M3 = m3 > 0.0f ? m3 * m3 : 0.0f;

    const float dot0 = P0x * x0x + P0y * x0y + P0z * x0z;
    const float dot1 = P1x * x1x + P1y * x1y + P1z * x1z;
    const float dot2 = P2x * x2x + P2y * x2y + P2z * x2z;
    const float dot3 = P3x * x3x + P3y * x3y + P3z * x3z;

    return 42.0f * (M0 * M0 * dot0 + M1 * M1 * dot1 +
                    M2 * M2 * dot2 + M3 * M3 * dot3);
}

static inline float dmCellGray(const DmParams* p, float u, float v, float t,
                               float aspect) {
    const float x = (u - 0.5f) * aspect + 0.5f;
    const float sx = fabsf(x - 0.5f) + 0.5f;
    const float k  = p->freq * p->blotScale;
    const float n  = dmSnoise3(sx * k, v * k, t);

    float g = fabsf(n);
    if (g < 0.0001f) g = 0.0001f;
    if (g > 1.0f)    g = 1.0f;
    return powf(g, p->gamma);
}

static inline float dmCellRadius(float gray, const DmParams* p) {
    float g = gray + p->bias;
    if (g < 0.0f) g = 0.0f;
    if (g > 1.0f) g = 1.0f;
    return g * 0.5f;
}

static inline int dmCellPixel(int x, int y, int cell, float radius,
                              int sx, int sy) {
    const float dx = (float)x + 0.5f - (float)cell * 0.5f;
    const float dy = (float)y + 0.5f - (float)cell * 0.5f;
    const float d  = sqrtf(dx * dx + dy * dy);
    const float r  = radius * (float)cell;

    static const int bayer[16] = {
        0, 8, 2, 10,  12, 4, 14, 6,  3, 11, 1, 9,  15, 7, 13, 5
    };
    const int t = bayer[(sy & 3) * 4 + (sx & 3)];
    const float edge = ((float)t + 0.5f) / 16.0f - 0.5f;
    return d <= r + edge * DM_AA_PX;
}
