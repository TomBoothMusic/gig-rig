#pragma once
// The amp model's curve (tanh), worked out exactly but many at a time.
//
// A Neural Amp Modeler model bends the sound with tanh several thousand times for every sample,
// and the C library's tanh, one number at a time, was about two thirds of the amp's whole work
// (measured 10 Dec 2026). This is the same curve to within the last digit or two a float can
// hold (a check holds it to 4e-7 of the true curve, about 130 dB under full level), written
// with no jumps so the compiler does four or eight at once. It is NOT the model's "fast tanh",
// which is a rough stand-in and changes the sound.
//
//   tanh |x| = m / (m + 2),  m = e^(2|x|) - 1
//
// with m built as 2^n * (e^r - 1) + (2^n - 1), so that small sounds keep all their digits.
#include <cstdint>
#include <cstring>

namespace gigrig::quicktanh
{
inline float one (float x) noexcept
{
    float ax = x < 0.0f ? -x : x;
    ax = ax > 9.0f ? 9.0f : ax;                       // tanh 9 is 1 to the last digit of a float
    const float y = ax + ax;
    const int n = (int) (y * 1.44269504088896341f + 0.5f);
    const float fn = (float) n;
    float r = y - fn * 0.693145751953125f;            // ln 2 in two parts, so r keeps its digits
    r -= fn * 1.42860682030941723212e-6f;
    // e^r - 1 for r within about 0.35 of nothing
    float q = 1.0f / 40320.0f;
    q = q * r + 1.0f / 5040.0f;
    q = q * r + 1.0f / 720.0f;
    q = q * r + 1.0f / 120.0f;
    q = q * r + 1.0f / 24.0f;
    q = q * r + 1.0f / 6.0f;
    q = q * r + 0.5f;
    q = q * r + 1.0f;
    q = q * r;
    std::int32_t bits = (n + 127) << 23;              // 2^n
    float p;
    std::memcpy (&p, &bits, sizeof (p));
    const float m = p * q + (p - 1.0f);
    const float t = m / (m + 2.0f);
    return x < 0.0f ? -t : t;
}

#if defined (__SSE2__) || defined (_M_X64)
 #define GIGRIG_QUICKTANH_FOURS 1
#endif

/** A whole row of numbers. On Intel and AMD processors four at a time, with the very sums of
    one() (every such processor a 64-bit system runs on has what this needs). */
void many (float* data, long size) noexcept;
}
