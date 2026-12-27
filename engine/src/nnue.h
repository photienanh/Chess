// Mạng đánh giá: (768 -> H) x 2 góc nhìn -> 1, kích hoạt SCReLU, 8 nhóm đầu ra theo số quân.
// Bàn cờ được lật ngang để vua luôn nằm ở cột a-d.
#pragma once
#include "chess.h"
#include <cstdio>
#include <algorithm>
#ifdef __AVX2__
#include <immintrin.h>
#endif
constexpr int H = 256, OB = 8, QA = 255, QB = 64, SCALE = 400;
struct alignas(64) Net { int16_t ftW[768][H], ftB[H], outW[OB][2 * H]; int32_t outB[OB]; };
inline Net net; inline bool netLoaded = false;   // chưa có mạng: chỉ đếm giá trị quân (thế hệ 0)

inline int bucketOf(int pieces) { return std::min(OB - 1, (pieces - 1) / 4); }
inline int feature(int persp, int ksq, int pc, int sq) {
    int f = (ksq & 4 ? 7 : 0) ^ (persp ? 56 : 0);
    return ((pc >= 6) != persp ? 384 : 0) + ptOf(pc) * 64 + (sq ^ f);
}
inline bool loadNet(const void* data, size_t n) {
    if (n < sizeof(Net)) return false;
    memcpy(&net, data, sizeof net); return netLoaded = true;
}
inline bool loadNetFile(const std::string& path) {
    FILE* f = fopen(path.c_str(), "rb"); if (!f) return false;
    std::vector<char> b(sizeof(Net)); size_t n = fread(b.data(), 1, b.size(), f); fclose(f);
    return loadNet(b.data(), n);
}

struct alignas(64) Acc { int16_t v[2][H]; bool ok[2]; bool refresh[2]; Dirty d; };

inline void refreshAcc(Acc& a, const Position& p, int c) {
    int k = p.king(c); int16_t* v = a.v[c]; memcpy(v, net.ftB, sizeof net.ftB);
    for (U64 o = p.occ(); o;) { int s = popLsb(o); const int16_t* w = net.ftW[feature(c, k, p.board[s], s)]; for (int i = 0; i < H; i++) v[i] += w[i]; }
    a.ok[c] = true;
}
inline void applyDirty(Acc& a, const Acc& prev, int c, int k) {
    const Dirty& d = a.d; const int16_t* o = prev.v[c]; int16_t* v = a.v[c];
    const int16_t *a0 = net.ftW[feature(c, k, d.addPc[0], d.addSq[0])], *s0 = net.ftW[feature(c, k, d.subPc[0], d.subSq[0])];
    if (d.nSub == 1) for (int i = 0; i < H; i++) v[i] = o[i] + a0[i] - s0[i];
    else {
        const int16_t* s1 = net.ftW[feature(c, k, d.subPc[1], d.subSq[1])];
        if (d.nAdd == 1) for (int i = 0; i < H; i++) v[i] = o[i] + a0[i] - s0[i] - s1[i];
        else { const int16_t* a1 = net.ftW[feature(c, k, d.addPc[1], d.addSq[1])]; for (int i = 0; i < H; i++) v[i] = o[i] + a0[i] + a1[i] - s0[i] - s1[i]; }
    }
    a.ok[c] = true;
}
inline int32_t dotScrelu(const int16_t* v, const int16_t* w) {
#ifdef __AVX2__
    __m256i sum = _mm256_setzero_si256(), z = sum, m = _mm256_set1_epi16(QA);
    for (int i = 0; i < H; i += 16) {
        __m256i x = _mm256_min_epi16(_mm256_max_epi16(_mm256_load_si256((const __m256i*)(v + i)), z), m);
        __m256i y = _mm256_mullo_epi16(x, _mm256_loadu_si256((const __m256i*)(w + i))); // |w| <= 127 nên không tràn
        sum = _mm256_add_epi32(sum, _mm256_madd_epi16(x, y));
    }
    __m128i s = _mm_add_epi32(_mm256_castsi256_si128(sum), _mm256_extracti128_si256(sum, 1));
    s = _mm_add_epi32(s, _mm_shuffle_epi32(s, 0x4e)); s = _mm_add_epi32(s, _mm_shuffle_epi32(s, 0xb1));
    return _mm_cvtsi128_si32(s);
#else
    int32_t s = 0; for (int i = 0; i < H; i++) { int x = std::clamp<int>(v[i], 0, QA); s += x * x * w[i]; } return s;
#endif
}
inline int netOutput(const Acc& a, const Position& p) {
    int b = bucketOf(popcnt(p.occ()));
    int64_t s = (int64_t)dotScrelu(a.v[p.stm], net.outW[b]) + dotScrelu(a.v[p.stm ^ 1], net.outW[b] + H);
    return (s / QA + net.outB[b]) * SCALE / (QA * QB);
}
inline int materialEval(const Position& p) {
    static const int V[5] = {100, 300, 300, 500, 900}; int s = 0;
    for (int t = 0; t < 5; t++) s += V[t] * (popcnt(p.pc(p.stm, t)) - popcnt(p.pc(p.stm ^ 1, t)));
    return s + int(p.key & 15) - 8; // nhiễu nhỏ để tự chơi đa dạng
}
