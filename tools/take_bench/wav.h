#pragma once
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <vector>
#include <string>
// Minimal WAV: reads PCM 16/24/32 or float32, first channel (or 'chan'); writes float32 mono.
inline bool readWav (const std::string& path, std::vector<float>& out, double& rate, int chan = 0)
{
    FILE* f = fopen (path.c_str(), "rb"); if (!f) return false;
    std::vector<unsigned char> d; unsigned char buf[65536]; size_t n;
    while ((n = fread (buf, 1, sizeof buf, f)) > 0) d.insert (d.end(), buf, buf + n);
    fclose (f);
    size_t p = 12; int fmt = 0, chs = 0, bits = 0;
    while (p + 8 <= d.size()) {
        uint32_t sz; memcpy (&sz, &d[p + 4], 4);
        if (!memcmp (&d[p], "fmt ", 4)) { uint16_t t; memcpy (&t, &d[p+8], 2); fmt = t; uint16_t c; memcpy (&c,&d[p+10],2); chs=c; uint32_t r; memcpy(&r,&d[p+12],4); rate=r; uint16_t b; memcpy(&b,&d[p+22],2); bits=b; if (fmt==0xFFFE) { uint16_t sub; memcpy(&sub,&d[p+32],2); fmt=sub; } }
        else if (!memcmp (&d[p], "data", 4)) {
            size_t bps = bits / 8, frames = std::min<size_t>(sz, d.size()-p-8) / (bps * chs);
            out.resize (frames);
            for (size_t i = 0; i < frames; ++i) {
                const unsigned char* s = &d[p + 8 + (i * chs + chan) * bps]; float v = 0;
                if (fmt == 3) memcpy (&v, s, 4);
                else if (bits == 16) { int16_t x; memcpy (&x, s, 2); v = x / 32768.0f; }
                else if (bits == 24) { int32_t x = (s[0] << 8) | (s[1] << 16) | (s[2] << 24); v = (x >> 8) / 8388608.0f; }
                else if (bits == 32) { int32_t x; memcpy (&x, s, 4); v = x / 2147483648.0f; }
                out[i] = v;
            }
            return true;
        }
        p += 8 + sz + (sz & 1);
    }
    return false;
}
inline void writeWav (const std::string& path, const std::vector<std::vector<float>>& chans, double rate)
{
    FILE* f = fopen (path.c_str(), "wb"); if (! f) { std::fprintf (stderr, "cannot write %s\n", path.c_str()); return; } const uint32_t c = chans.size(), n = chans[0].size(), bytes = n * c * 4;
    auto w32 = [&](uint32_t v){ fwrite (&v,4,1,f); }; auto w16 = [&](uint16_t v){ fwrite(&v,2,1,f); };
    fwrite ("RIFF",1,4,f); w32 (36 + bytes); fwrite ("WAVEfmt ",1,8,f); w32 (16); w16 (3); w16 (c); w32 ((uint32_t) rate); w32 ((uint32_t) rate * 4 * c); w16 (4*c); w16 (32);
    fwrite ("data",1,4,f); w32 (bytes);
    for (uint32_t i = 0; i < n; ++i) for (uint32_t k = 0; k < c; ++k) fwrite (&chans[k][i],4,1,f);
    fclose (f);
}
