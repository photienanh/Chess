// Huấn luyện mạng trên CPU: Adam, đa luồng, không cần thư viện ngoài.
// trainer <ra.nnue> <số epoch> <lambda> <lr> <luồng> <file dữ liệu...>
// Nhãn = lambda * kết quả ván + (1 - lambda) * sigmoid(điểm search / SCALE)
#include "nnue.h"
#include <thread>
#include <cmath>
#include <chrono>
#include <numeric>
struct Rec { U64 occ; uint8_t pcs[16]; int16_t score; uint8_t stm, result, pad[4]; };
struct Params { float ftW[768][H], ftB[H], outW[OB][2 * H], outB[OB]; };
constexpr size_t NP = sizeof(Params) / 4; constexpr int BATCH = 16384;
static Params *W, *M, *V;
static inline float sigm(float x) { return 1.f / (1.f + std::exp(-x)); }

static double sample(const Rec& r, float lambda, Params* g) { // trả về loss, cộng gradient vào g
    int idx[2][32], n = 0, k[2] = {0, 0}; uint8_t pc[32], sq[32];
    for (U64 o = r.occ; o; n++) { sq[n] = popLsb(o); pc[n] = r.pcs[n / 2] >> (n % 2 * 4) & 15; if (ptOf(pc[n]) == K) k[pc[n] >= 6] = sq[n]; }
    alignas(64) float a[2][H], c[2][H];
    for (int s = 0; s < 2; s++) {
        int p = s ^ r.stm; memcpy(a[s], W->ftB, sizeof a[s]);
        for (int i = 0; i < n; i++) { idx[s][i] = feature(p, k[p], pc[i], sq[i]); const float* w = W->ftW[idx[s][i]]; for (int j = 0; j < H; j++) a[s][j] += w[j]; }
    }
    int b = bucketOf(n); float y = W->outB[b];
    for (int s = 0; s < 2; s++) { const float* w = W->outW[b] + s * H; float t = 0; for (int j = 0; j < H; j++) { c[s][j] = std::min(std::max(a[s][j], 0.f), 1.f); t += c[s][j] * c[s][j] * w[j]; } y += t; }
    float q = sigm(y), t = lambda * r.result * 0.5f + (1 - lambda) * sigm(r.score / float(SCALE)), e = q - t;
    if (g) {
        float d = 2 * e * q * (1 - q); g->outB[b] += d;
        for (int s = 0; s < 2; s++) {
            const float* w = W->outW[b] + s * H; float* gw = g->outW[b] + s * H; alignas(64) float ga[H];
            for (int j = 0; j < H; j++) { gw[j] += d * c[s][j] * c[s][j]; ga[j] = (a[s][j] > 0 && a[s][j] < 1) ? 2 * d * c[s][j] * w[j] : 0.f; }
            for (int j = 0; j < H; j++) g->ftB[j] += ga[j];
            for (int i = 0; i < n; i++) { float* gf = g->ftW[idx[s][i]]; for (int j = 0; j < H; j++) gf[j] += ga[j]; }
        }
    }
    return e * e;
}
template <class F> static void parallel(int T, F f) { std::vector<std::thread> v; for (int t = 0; t < T; t++) v.emplace_back(f, t); for (auto& x : v) x.join(); }
int main(int argc, char** argv) {
    if (argc < 7) { fprintf(stderr, "trainer out.nnue epochs lambda lr threads data...\n"); return 1; }
    int epochs = atoi(argv[2]), T = atoi(argv[5]); float lambda = atof(argv[3]), lr0 = atof(argv[4]);
    std::vector<Rec> data, val;
    for (int i = 6; i < argc; i++) {
        FILE* f = fopen(argv[i], "rb"); if (!f) { perror(argv[i]); return 1; }
        fseek(f, 0, SEEK_END); size_t n = ftell(f) / 32, o = data.size(), nv = std::min<size_t>(n / 50, 200000); rewind(f);
        data.resize(o + n); if (fread(&data[o], 32, n, f) != n) return 1; fclose(f);
        val.insert(val.end(), data.end() - nv, data.end()); data.resize(data.size() - nv); // giữ lại các ván cuối để kiểm định
    }
    Rng rng(12345); for (size_t i = data.size() - 1; i > 0; i--) std::swap(data[i], data[rng.next() % (i + 1)]);
    auto alloc = [] { auto p = (Params*)aligned_alloc(64, (sizeof(Params) + 63) / 64 * 64); memset(p, 0, sizeof(Params)); return p; };
    W = alloc(); M = alloc(); V = alloc(); std::vector<Params*> G(T); for (auto& g : G) g = alloc();
    auto uni = [&](float r) { return (float((rng.next() >> 11) * 0x1p-53) * 2 - 1) * r; };
    for (auto& r : W->ftW) for (float& x : r) x = uni(0.036f);
    for (auto& r : W->outW) for (float& x : r) x = uni(0.044f);
    for (float& x : W->ftB) x = 0.1f; // khởi tạo ngẫu nhiên: không có kiến thức cờ nào trong mạng
    size_t nb = data.size() / BATCH, steps = nb * epochs, step = 0; printf("train %zu val %zu, %zu batch/epoch\n", data.size(), val.size(), nb);
    if (!nb) return 1;
    for (int ep = 1; ep <= epochs; ep++) {
        auto t0 = std::chrono::steady_clock::now(); double loss = 0;
        size_t off = rng.next() % data.size(), mul; do mul = rng.next() % data.size() | 1; while (std::gcd(mul, data.size()) != 1);
        for (size_t b = 0; b < nb; b++) {
            step++; std::vector<double> ls(T, 0);
            float prog = float(step) / steps, lr = lr0 * (step < 200 ? step / 200.f : 1) * (0.01f + 0.99f * 0.5f * (1 + std::cos(prog * 3.14159265f)));
            float c1 = 1 - std::pow(0.9, step), c2 = 1 - std::pow(0.999, step);
            parallel(T, [&](int t) { double l = 0; for (size_t i = b * BATCH + t; i < (b + 1) * BATCH; i += T) l += sample(data[((unsigned __int128)i * mul + off) % data.size()], lambda, G[t]); ls[t] = l; });
            parallel(T, [&](int t) {
                size_t lo = NP * t / T, hi = NP * (t + 1) / T; float *w = (float*)W, *m = (float*)M, *v = (float*)V;
                for (size_t i0 = lo; i0 < hi; i0 += 1024) {
                    size_t i1 = std::min(hi, i0 + 1024); float s[1024] = {};
                    for (auto g : G) { float* x = (float*)g; for (size_t i = i0; i < i1; i++) { s[i - i0] += x[i]; x[i] = 0; } }
                    for (size_t i = i0; i < i1; i++) {
                        float gr = s[i - i0] / BATCH; m[i] = 0.9f * m[i] + 0.1f * gr; v[i] = 0.999f * v[i] + 0.001f * gr * gr;
                        w[i] = w[i] * (1 - lr * 0.01f) - lr * (m[i] / c1) / (std::sqrt(v[i] / c2) + 1e-8f);
                        w[i] = std::min(std::max(w[i], -1.98f), 1.98f);
                    }
                }
            });
            for (double l : ls) loss += l;
        }
        std::vector<double> vl(T, 0); parallel(T, [&](int t) { double l = 0; for (size_t i = t; i < val.size(); i += T) l += sample(val[i], lambda, nullptr); vl[t] = l; });
        printf("epoch %d train %.6f val %.6f  %.0fs\n", ep, loss / (nb * BATCH), std::accumulate(vl.begin(), vl.end(), 0.0) / std::max<size_t>(1, val.size()), std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count()); fflush(stdout);
    }
    auto qz = [](float x, int s) { return (int)std::lround(x * s); };
    for (int i = 0; i < 768; i++) for (int j = 0; j < H; j++) net.ftW[i][j] = qz(W->ftW[i][j], QA);
    for (int j = 0; j < H; j++) net.ftB[j] = qz(W->ftB[j], QA);
    for (int b = 0; b < OB; b++) { for (int j = 0; j < 2 * H; j++) net.outW[b][j] = qz(W->outW[b][j], QB); net.outB[b] = qz(W->outB[b], QA * QB); }
    FILE* f = fopen(argv[1], "wb"); if (!f || fwrite(&net, sizeof net, 1, f) != 1) { perror(argv[1]); return 1; } fclose(f);
}
