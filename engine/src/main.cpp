// Engine UCI + tự chơi sinh dữ liệu (RL).
#include "search.h"
#include <iostream>
#include <thread>
#include <atomic>
#include <mutex>
#ifdef EMBED
#ifdef __APPLE__ // Mach-O: tên section khác và ký hiệu C có thêm dấu _
#define RODATA ".section __TEXT,__const"
#define SYM(x) "_" x
#else
#define RODATA ".section .rodata"
#define SYM(x) x
#endif
__asm__(RODATA "\n.balign 64\n.globl " SYM("embNet") "\n" SYM("embNet") ":\n.incbin \"" EMBED "\"\n.globl " SYM("embEnd") "\n" SYM("embEnd") ":\n.byte 0\n.text\n");
extern "C" const char embNet[], embEnd[];
#endif

// Bản ghi 32 byte; điểm và kết quả theo góc nhìn bên sắp đi.
struct Rec { U64 occ; uint8_t pcs[16]; int16_t score; uint8_t stm, result, pad[4]; };
static_assert(sizeof(Rec) == 32);
static Rec pack(const Position& p, int score) {
    Rec r{}; r.occ = p.occ(); r.score = score; r.stm = p.stm; int i = 0;
    for (U64 o = r.occ; o; i++) { int s = popLsb(o); r.pcs[i / 2] |= p.board[s] << (i % 2 * 4); }
    return r;
}
static bool randomOpening(Rng& r, Position& p, std::vector<U64>& keys, int plies) {
    p.setFen(STARTPOS); keys.clear();
    for (int i = 0; i < plies; i++) {
        MoveList l; p.legalMoves(l); if (!l.n) return false;
        keys.push_back(p.key); p.make(l.m[r.next() % l.n]);
    }
    MoveList l; p.legalMoves(l); return l.n > 0;
}
// Tự chơi: mỗi nước search ~nodes nút; nhãn = điểm search (bootstrap) + kết quả ván.
static void datagen(const std::string& out, U64 target, U64 nodes, int threads, U64 seed) {
    FILE* f = fopen(out.c_str(), "wb"); if (!f) { perror("datagen"); exit(1); }
    std::atomic<U64> total{0}, games{0}, res[3]{}; std::mutex mu; double t0 = nowMs(); std::vector<std::thread> ts;
    for (int t = 0; t < threads; t++) ts.emplace_back([&, t] {
        auto s = std::make_unique<Searcher>(8192); Rng rng(seed * 1000003 + t * 7919);
        while (total < target) {
            Position p; std::vector<U64> keys; if (!randomOpening(rng, p, keys, 7 + (rng.next() & 1) + (rng.next() % 4 == 0) * 2)) continue;
            s->clear(); Limits L; L.softNodes = nodes; L.hardNodes = nodes * 8;
            s->go(p, keys, L); if (std::abs(s->bestScore) > 500) continue;
            std::vector<Rec> g; int win = 0, draw = 0, result = -1; // result: 0 đen thắng, 1 hoà, 2 trắng thắng
            while (result < 0) {
                Move m = s->go(p, keys, L);
                if (!m) { result = p.inCheck() ? (p.stm ? 2 : 0) : 1; break; }
                int sc = s->bestScore;
                if (std::abs(sc) > MATED) { result = (sc > 0) == (p.stm == WHITE) ? 2 : 0; break; }
                win = std::abs(sc) > 1500 ? win + 1 : 0; draw = std::abs(sc) < 8 && p.full > 40 ? draw + 1 : 0;
                if (win >= 6) { result = (sc > 0) == (p.stm == WHITE) ? 2 : 0; break; }
                if (draw >= 10 || p.full > 250) { result = 1; break; }
                if (!p.inCheck() && !isNoisy(m)) g.push_back(pack(p, sc));
                keys.push_back(p.key); p.make(m);
                if (p.insufficient() || (p.half >= 100 && !p.inCheck())) result = 1;
                int c = 0; for (int i = (int)keys.size() - 4; i >= 0 && i >= (int)keys.size() - p.half; i -= 2) c += keys[i] == p.key;
                if (c >= 2) result = 1;
            }
            for (auto& r : g) r.result = r.stm ? 2 - result : result;
            std::lock_guard<std::mutex> lk(mu); fwrite(g.data(), 32, g.size(), f); res[result]++;
            U64 n = total += g.size();
            if (++games % 2000 == 0) { printf("games %llu pos %llu  %.0f pos/s  W/D/L %llu/%llu/%llu\n", (unsigned long long)games, (unsigned long long)n, n / (nowMs() - t0) * 1000, (unsigned long long)res[2], (unsigned long long)res[1], (unsigned long long)res[0]); fflush(stdout); }
        }
    });
    for (auto& t : ts) t.join(); fclose(f);
    printf("DONE games %llu pos %llu time %.0fs\n", (unsigned long long)games, (unsigned long long)total, (nowMs() - t0) / 1000);
}
static void bench() {
    const char* F[] = {STARTPOS.c_str(), "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1", "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1", "r1bq1rk1/pp2ppbp/2np1np1/8/3NP3/2N1BP2/PPPQ2PP/R3KB1R w KQ - 3 9", "8/8/1p1r1k2/p1pPN1p1/P3KnP1/1P6/8/3R4 b - - 0 1", "6k1/5ppp/8/8/8/8/5PPP/3R2K1 w - - 0 1"};
    auto s = std::make_unique<Searcher>(16384); U64 n = 0; double t = nowMs();
    for (auto f : F) { Position p; p.setFen(f); s->clear(); Limits L; L.depth = 14; Move m = s->go(p, {}, L); printf("%s %d %llu\n", moveStr(m).c_str(), s->bestScore, (unsigned long long)s->nodes); n += s->nodes; }
    t = nowMs() - t; printf("%llu nodes %.0f nps\n", (unsigned long long)n, n / t * 1000);
}
static U64 perft(const Position& p, int d) { MoveList l; p.legalMoves(l); if (d <= 1) return l.n; U64 n = 0; for (int i = 0; i < l.n; i++) { Position q = p; q.make(l.m[i]); n += perft(q, d - 1); } return n; }

static void uci() {
    Pool pool(64 << 10); Position p; p.setFen(STARTPOS); std::vector<U64> keys; std::string line; double overhead = 20;
    while (std::getline(std::cin, line)) {
        std::istringstream is(line); std::string c; is >> c;
        if (c == "uci") printf("id name UETChess\nid author photienanh\noption name Hash type spin default 64 min 1 max 4096\noption name Threads type spin default 1 min 1 max 256\noption name EvalFile type string default <embedded>\noption name MoveOverhead type spin default 20 min 0 max 1000\nuciok\n");
        else if (c == "isready") printf("readyok\n");
        else if (c == "ucinewgame") pool.clear();
        else if (c == "setoption") {
            std::string x, name, val; is >> x >> name >> x; std::getline(is, val); if (!val.empty()) val.erase(0, val.find_first_not_of(' '));
            if (name == "Hash") pool.tt->resize((size_t)atoi(val.c_str()) << 10); else if (name == "Threads") pool.setThreads(std::clamp(atoi(val.c_str()), 1, 256)); else if (name == "MoveOverhead") overhead = atoi(val.c_str());
            else if (name == "EvalFile" && !loadNetFile(val)) printf("info string cannot load %s\n", val.c_str());
        } else if (c == "position") {
            std::string t, f; is >> t; if (t == "startpos") { f = STARTPOS; is >> t; } else while (is >> t && t != "moves") f += t + " ";
            p.setFen(f); keys.clear();
            while (is >> t) { Move m = parseMove(p, t); if (!m) { printf("info string illegal move %s\n", t.c_str()); break; } keys.push_back(p.key); p.make(m); }
        } else if (c == "go") {
            Limits L; L.print = true; std::string t; double v, tm[2] = {-1, -1}, inc[2] = {0, 0}, mtg = 0, mt = -1;
            while (is >> t) { if (t == "infinite") continue; if (!(is >> v)) break; if (t == "wtime") tm[0] = v; else if (t == "btime") tm[1] = v; else if (t == "winc") inc[0] = v; else if (t == "binc") inc[1] = v; else if (t == "movestogo") mtg = v; else if (t == "movetime") mt = v; else if (t == "depth") L.depth = std::min<int>(v, MAXPLY - 8); else if (t == "nodes") L.softNodes = L.hardNodes = v; }
            if (mt >= 0) L.hard = std::max(1.0, mt - overhead);
            else if (tm[p.stm] >= 0) {
                double T = std::max(1.0, tm[p.stm] - overhead), base = T / (mtg ? std::min(mtg, 25.0) + 1 : 22) + inc[p.stm] * 0.75;
                L.soft = std::min(base * 0.75, T * 0.5); L.hard = std::min(base * 3.5, T * 0.7);
            }
            printf("bestmove %s\n", moveStr(pool.go(p, keys, L)).c_str());
        } else if (c == "eval") { auto& s = pool.s[0]; s->acc[0].ok[0] = s->acc[0].ok[1] = false; s->acc[0].refresh[0] = s->acc[0].refresh[1] = true; printf("%d\n", s->rawEval(p, 0)); }
        else if (c == "quit") break;
        fflush(stdout);
    }
}
int main(int argc, char** argv) {
    initTables(); initSearch();
#ifdef EMBED
    loadNet(embNet, embEnd - embNet);
#endif
    std::string c = argc > 1 ? argv[1] : ""; const char* nf = getenv("NET");
    if (nf && !loadNetFile(nf)) { if (std::string(nf) == "none") netLoaded = false; else { fprintf(stderr, "cannot load %s\n", nf); return 1; } }
    if (c == "bench") bench();
    else if (c == "datagen" && argc == 7) datagen(argv[2], atoll(argv[3]), atoll(argv[4]), atoi(argv[5]), atoll(argv[6])); // out positions nodes threads seed
    else if (c == "book" && argc == 4) { // sách khai cuộc ngẫu nhiên, cân bằng
        Rng r(atoll(argv[3])); auto s = std::make_unique<Searcher>(8192); Limits L; L.softNodes = 20000; L.hardNodes = 100000;
        for (int n = 0; n < atoi(argv[2]);) { Position p; std::vector<U64> k; if (!randomOpening(r, p, k, 8)) continue; s->clear(); s->go(p, k, L); if (std::abs(s->bestScore) > 90) continue; puts(p.fen().c_str()); n++; }
    } else if (c == "perft" && argc >= 3) { // đọc FEN từ stdin
        std::string l; while (std::getline(std::cin, l)) { Position p; p.setFen(l); printf("%llu\n", (unsigned long long)perft(p, atoi(argv[2]))); }
    } else uci();
}
