#include "QuickTanh.h"

#if GIGRIG_QUICKTANH_FOURS
 #include <emmintrin.h>
#endif

namespace gigrig::quicktanh
{
void many (float* data, long size) noexcept
{
    long i = 0;

   #if GIGRIG_QUICKTANH_FOURS
    const __m128 signBit = _mm_set1_ps (-0.0f);
    const __m128 oneF = _mm_set1_ps (1.0f);

    for (; i + 4 <= size; i += 4)
    {
        const __m128 x = _mm_loadu_ps (data + i);
        const __m128 sign = _mm_and_ps (x, signBit);
        const __m128 ax = _mm_min_ps (_mm_andnot_ps (signBit, x), _mm_set1_ps (9.0f));
        const __m128 y = _mm_add_ps (ax, ax);
        const __m128i n = _mm_cvttps_epi32 (_mm_add_ps (_mm_mul_ps (y, _mm_set1_ps (1.44269504088896341f)), _mm_set1_ps (0.5f)));
        const __m128 fn = _mm_cvtepi32_ps (n);
        __m128 r = _mm_sub_ps (y, _mm_mul_ps (fn, _mm_set1_ps (0.693145751953125f)));
        r = _mm_sub_ps (r, _mm_mul_ps (fn, _mm_set1_ps (1.42860682030941723212e-6f)));

        __m128 q = _mm_set1_ps (1.0f / 40320.0f);
        q = _mm_add_ps (_mm_mul_ps (q, r), _mm_set1_ps (1.0f / 5040.0f));
        q = _mm_add_ps (_mm_mul_ps (q, r), _mm_set1_ps (1.0f / 720.0f));
        q = _mm_add_ps (_mm_mul_ps (q, r), _mm_set1_ps (1.0f / 120.0f));
        q = _mm_add_ps (_mm_mul_ps (q, r), _mm_set1_ps (1.0f / 24.0f));
        q = _mm_add_ps (_mm_mul_ps (q, r), _mm_set1_ps (1.0f / 6.0f));
        q = _mm_add_ps (_mm_mul_ps (q, r), _mm_set1_ps (0.5f));
        q = _mm_add_ps (_mm_mul_ps (q, r), oneF);
        q = _mm_mul_ps (q, r);

        const __m128 p = _mm_castsi128_ps (_mm_slli_epi32 (_mm_add_epi32 (n, _mm_set1_epi32 (127)), 23));
        const __m128 m = _mm_add_ps (_mm_mul_ps (p, q), _mm_sub_ps (p, oneF));
        const __m128 t = _mm_div_ps (m, _mm_add_ps (m, _mm_set1_ps (2.0f)));
        _mm_storeu_ps (data + i, _mm_or_ps (t, sign));
    }
   #endif

    for (; i < size; ++i)
        data[i] = one (data[i]);
}
}
