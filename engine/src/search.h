// Alpha-beta (PVS) với bảng băm và các kỹ thuật cắt tỉa quen thuộc.
#pragma once
#include "nnue.h"
#include <atomic>
#include <chrono>
#include <cmath>
#include <functional>
#include <memory>
#include <thread>
#ifndef _WIN32
#include <pthread.h>
#endif
constexpr int INF = 32001, MATE = 32000, MATED = 31000, MAXPLY = 128, NOVAL = 32002;
inline double nowMs() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

enum { B_NONE, B_UPPER, B_LOWER, B_EXACT };
struct TTEntry { uint32_t key; int16_t score, eval; uint16_t move; uint8_t depth, ageBound; };
// Bảng băm dùng chung cho mọi luồng, không khoá: ô bị hai luồng ghi chồng lên nhau sẽ lệch khoá nên bị coi là trống.
struct TT {
    struct Slot { std::atomic<uint32_t> w[3]; };
    std::unique_ptr<Slot[]> t; size_t n = 0; uint8_t age = 0;
    void resize(size_t kb) { t.reset(); n = std::max<size_t>(1024, kb * 1024 / sizeof(Slot)); t.reset(new Slot[n]); clear(); }
    void clear() { for (size_t i = 0; i < n; i++) for (auto& x : t[i].w) x.store(0, std::memory_order_relaxed); age = 0; }
    Slot& slot(U64 k) const { return t[(unsigned __int128)k * n >> 64]; }
    TTEntry get(U64 k) const {
        const Slot& s = slot(k); uint32_t w[3]; for (int i = 0; i < 3; i++) w[i] = s.w[i].load(std::memory_order_relaxed);
        w[0] ^= w[1] ^ w[2]; TTEntry e; memcpy(&e, w, sizeof e); return e;
    }
    void put(U64 k, const TTEntry& e) {
        Slot& s = slot(k); uint32_t w[3]; memcpy(w, &e, sizeof e); w[0] ^= w[1] ^ w[2];
        for (int i = 0; i < 3; i++) s.w[i].store(w[i], std::memory_order_relaxed);
    }
};
static_assert(sizeof(TTEntry) == 12 && sizeof(TT::Slot) == 12);
// Bộ đếm một luồng ghi, luồng khác đọc được.
struct Counter {
    std::atomic<U64> v{0};
    operator U64() const { return v.load(std::memory_order_relaxed); }
    void operator++(int) { v.store(*this + 1, std::memory_order_relaxed); }
    void operator=(U64 x) { v.store(x, std::memory_order_relaxed); }
};

struct Limits { double soft = 1e18, hard = 1e18; U64 softNodes = ~0ULL, hardNodes = ~0ULL; int depth = MAXPLY - 8; bool print = false; };
inline int lmrT[64][64];
inline void initSearch() { for (int d = 1; d < 64; d++) for (int m = 1; m < 64; m++) lmrT[d][m] = int(0.8 + std::log(d) * std::log(m) / 2.2); }

struct Searcher {
    typedef int16_t PieceTo[12][64];
    struct Stack { Move move, excluded, killer; int eval; PieceTo* cont; };
    std::shared_ptr<TT> table; TT& tt; Counter nodes; std::atomic<bool> stop{false}; Limits lim; double t0 = 0;
    std::vector<U64> keys; size_t rootKeys = 0;          // khoá các thế cờ đã qua (kể cả ván đấu)
    int16_t hist[2][64][64], capHist[12][64][6]; PieceTo contHist[12][64], contNull;
    int16_t corrP[2][16384], corrN[2][2][16384];
    Stack stk[MAXPLY + 8]; Acc acc[MAXPLY + 8]; Move pv[MAXPLY + 2][MAXPLY + 2]; int pvLen[MAXPLY + 2]; U64 rootNodes[4096 * 16];
    Move best; int bestScore, rootDepth;
    const std::vector<std::unique_ptr<Searcher>>* team = nullptr; // các luồng tìm cùng, để cộng tổng số nút khi in

    explicit Searcher(size_t kb) : table(std::make_shared<TT>()), tt(*table) { tt.resize(kb); clearHistory(); }
    explicit Searcher(std::shared_ptr<TT> shared) : table(std::move(shared)), tt(*table) { clearHistory(); }
    void clear() { tt.clear(); clearHistory(); }
    void clearHistory() {
        memset(hist, 0, sizeof hist); memset(capHist, 0, sizeof capHist); memset(contHist, 0, sizeof contHist);
        memset(contNull, 0, sizeof contNull); memset(corrP, 0, sizeof corrP); memset(corrN, 0, sizeof corrN);
    }
    // ---- Đánh giá ----
    int rawEval(const Position& p, int ply) {
        if (!netLoaded) return materialEval(p);
        for (int c = 0; c < 2; c++) if (!acc[ply].ok[c]) {
            int i = ply; while (i > 0 && !acc[i].ok[c] && !acc[i].refresh[c]) i--;
            if (!acc[i].ok[c]) refreshAcc(acc[ply], p, c);
            else for (int k = p.king(c); i < ply; i++) applyDirty(acc[i + 1], acc[i], c, k);
        }
        return std::clamp(netOutput(acc[ply], p), -28000, 28000);
    }
    int correct(const Position& p, int e) const {
        int c = corrP[p.stm][p.pawnKey & 16383] * 2 + corrN[0][p.stm][p.npKey[0] & 16383] + corrN[1][p.stm][p.npKey[1] & 16383];
        e = e * (220 - std::min<int>(p.half, 100)) / 220 + c / 512;
        return std::clamp(e, -28000, 28000);
    }
    void updateCorr(const Position& p, int diff, int depth) {
        int b = std::clamp(diff * depth / 8, -256, 256) * 8;
        auto up = [&](int16_t& x) { x += b - x * std::abs(b) / 16384; };
        up(corrP[p.stm][p.pawnKey & 16383]); up(corrN[0][p.stm][p.npKey[0] & 16383]); up(corrN[1][p.stm][p.npKey[1] & 16383]);
    }
    // ---- Tiện ích ----
    bool isDraw(const Position& p) const {
        if (p.insufficient()) return true;
        if (p.half >= 100) { if (!p.inCheck()) return true; MoveList l; p.legalMoves(l); return l.n > 0; }
        int n = keys.size(), cnt = 0; // keys.back() là thế hiện tại
        for (int i = n - 5; i >= 0 && i >= n - 1 - p.half; i -= 2)
            if (keys[i] == p.key && (i >= (int)rootKeys || ++cnt == 2)) return true;
        return false;
    }
    void doMove(Position& q, Move m, int ply) {
        const int pc = q.board[from(m)]; Acc& a = acc[ply + 1];
        q.make(m, &a.d); a.ok[0] = a.ok[1] = a.refresh[0] = a.refresh[1] = false;
        if (ptOf(pc) == K && ((from(m) ^ to(m)) & 4)) a.refresh[pc >= 6] = true;
        stk[ply + 4].move = m; stk[ply + 4].cont = &contHist[pc][to(m)];
        keys.push_back(q.key); nodes++;
        __builtin_prefetch(&tt.slot(q.key));
    }
    void checkTime() {
        if (nodes >= lim.hardNodes || ((nodes & 1023) == 0 && nowMs() - t0 >= lim.hard)) stop = true;
    }
    static int toTT(int s, int ply) { return s > MATED ? s + ply : s < -MATED ? s - ply : s; }
    static int fromTT(int s, int ply) { return s > MATED ? s - ply : s < -MATED ? s + ply : s; }
    void store(U64 key, int score, int eval, Move m, int depth, int bound, int ply) {
        TTEntry e = tt.get(key); uint32_t k = key;
        if (e.key == k && !m) m = e.move;
        if (e.key != k || bound == B_EXACT || depth + 4 > e.depth || (e.ageBound >> 2) != tt.age)
            tt.put(key, {k, (int16_t)toTT(score, ply), (int16_t)eval, m, (uint8_t)std::max(depth, 0), uint8_t(tt.age << 2 | bound)});
    }
    static void grav(int16_t& h, int b) { h += b - h * std::abs(b) / 16384; }
    int quietHist(const Position& p, Move m, int ply) {
        int pc = p.board[from(m)], t = to(m); Stack* s = &stk[ply + 4];
        return hist[p.stm][from(m)][t] + (*s[-1].cont)[pc][t] + (*s[-2].cont)[pc][t] + (*s[-4].cont)[pc][t] / 2;
    }
    int16_t& capH(const Position& p, Move m) { int v = p.board[to(m)]; return capHist[p.board[from(m)]][to(m)][v == EMPTY ? P : ptOf(v)]; }
    void scoreMoves(const Position& p, const MoveList& l, int* sc, Move ttm, int ply, bool qs) {
        static const int V[6] = {100, 300, 300, 500, 900, 0};
        for (int i = 0; i < l.n; i++) {
            Move m = l.m[i];
            if (m == ttm) sc[i] = 1 << 30;
            else if (isNoisy(m)) {
                int v = p.board[to(m)], s = (v == EMPTY ? 100 : V[ptOf(v)]) * 16 + (isPromo(m) ? 12000 : 0) + capH(p, m) / 3;
                sc[i] = s + (qs || p.see(m, -20 - capH(p, m) / 128) ? 10000000 : -10000000);
            } else if (qs) sc[i] = quietHist(p, m, ply);
            else sc[i] = m == stk[ply + 4].killer ? 9000000 : quietHist(p, m, ply) - (isPromo(m) ? 5000000 : 0);
        }
    }
    static Move pick(MoveList& l, int* sc, int i) {
        int b = i; for (int j = i + 1; j < l.n; j++) if (sc[j] > sc[b]) b = j;
        std::swap(l.m[i], l.m[b]); std::swap(sc[i], sc[b]); return l.m[i];
    }

    int qsearch(const Position& p, int alpha, int beta, int ply) {
        checkTime(); if (stop) return 0;
        if (isDraw(p)) return 0;
        if (ply >= MAXPLY) return p.inCheck() ? 0 : correct(p, rawEval(p, ply));
        bool pvNode = beta - alpha > 1;
        TTEntry e = tt.get(p.key); bool hit = e.key == (uint32_t)p.key && (e.ageBound & 3); int bound = hit ? e.ageBound & 3 : 0, ts = hit ? fromTT(e.score, ply) : NOVAL;
        if (hit && !pvNode && (bound == B_EXACT || (bound == B_LOWER && ts >= beta) || (bound == B_UPPER && ts <= alpha))) return ts;
        int raw = NOVAL, best = -MATE + ply, stand = -INF;
        if (!p.inCheck()) {
            raw = hit && e.eval != NOVAL ? e.eval : rawEval(p, ply); stand = correct(p, raw);
            if (hit && std::abs(ts) < MATED && (bound == B_EXACT || (bound == B_LOWER && ts > stand) || (bound == B_UPPER && ts < stand))) stand = ts;
            best = stand; if (best >= beta) return best; alpha = std::max(alpha, best);
        }
        MoveList l; p.gen(l, !p.inCheck()); int sc[256]; scoreMoves(p, l, sc, hit ? e.move : 0, ply, true);
        Move bm = 0; int old = alpha;
        for (int i = 0; i < l.n; i++) {
            Move m = pick(l, sc, i); if (!p.legal(m)) continue;
            if (best > -MATED) {
                if (p.inCheck() ? !isNoisy(m) : false) continue;
                if (!p.inCheck()) {
                    int v = p.board[to(m)]; static const int V[6] = {100, 320, 330, 500, 950, 0};
                    if (!isPromo(m) && stand + 180 + (v == EMPTY ? 100 : V[ptOf(v)]) <= alpha && !p.see(m, 1)) { best = std::max(best, std::min(alpha, stand + 180)); continue; }
                    if (!p.see(m, -20)) continue;
                }
            }
            Position q = p; doMove(q, m, ply);
            int s = -qsearch(q, -beta, -alpha, ply + 1); keys.pop_back(); if (stop) return 0;
            if (s > best) { best = s; if (s > alpha) { alpha = s; bm = m; if (s >= beta) break; } }
        }
        store(p.key, best, raw, bm, 0, best >= beta ? B_LOWER : best > old ? B_EXACT : B_UPPER, ply);
        return best;
    }

    int search(const Position& p, int alpha, int beta, int depth, int ply, bool cut) {
        bool pvNode = beta - alpha > 1, root = ply == 0; pvLen[ply] = 0;
        if (depth <= 0) return qsearch(p, alpha, beta, ply);
        checkTime(); if (stop) return 0;
        if (!root) {
            if (isDraw(p)) return 0;
            if (ply >= MAXPLY) return p.inCheck() ? 0 : correct(p, rawEval(p, ply));
            alpha = std::max(alpha, -MATE + ply); beta = std::min(beta, MATE - ply - 1); if (alpha >= beta) return alpha;
        }
        Stack* ss = &stk[ply + 4]; Move excl = ss->excluded; bool chk = p.inCheck();
        TTEntry e = tt.get(p.key); bool hit = !excl && e.key == (uint32_t)p.key && (e.ageBound & 3);
        int bound = hit ? e.ageBound & 3 : 0, ts = hit ? fromTT(e.score, ply) : NOVAL; Move ttm = hit ? e.move : 0;
        if (root) ttm = best ? best : ttm;
        if (hit && !pvNode && e.depth >= depth && p.half < 90 && (bound == B_EXACT || (bound == B_LOWER && ts >= beta) || (bound == B_UPPER && ts <= alpha))) return ts;
        int raw = NOVAL, eval = -INF; stk[ply + 5].killer = 0;
        if (chk) ss->eval = NOVAL;
        else if (excl) eval = ss->eval;
        else {
            raw = hit && e.eval != NOVAL ? e.eval : rawEval(p, ply); eval = ss->eval = correct(p, raw);
            if (hit && std::abs(ts) < MATED && (bound == B_EXACT || (bound == B_LOWER && ts > eval) || (bound == B_UPPER && ts < eval))) eval = ts;
        }
        bool improving = !chk && ply >= 2 && (ss[-2].eval != NOVAL ? ss->eval > ss[-2].eval : ply >= 4 && ss[-4].eval != NOVAL && ss->eval > ss[-4].eval);
        if (!excl && !ttm && depth >= 4 && (pvNode || cut)) depth--;

        if (!pvNode && !chk && !excl && std::abs(beta) < MATED) {
            if (depth <= 8 && eval - 75 * (depth - improving) >= beta) return (eval + beta) / 2;
            if (depth <= 3 && eval + 250 * depth + 100 < alpha) { int s = qsearch(p, alpha, beta, ply); if (s <= alpha) return s; if (stop) return 0; }
            if (depth >= 3 && eval >= beta && ss->eval >= beta - 20 * depth + 100 && ss[-1].move && p.hasNonPawn(p.stm)) {
                int r = 3 + depth / 3 + std::min((eval - beta) / 200, 3);
                Position q = p; q.makeNull(); Acc& a = acc[ply + 1];
                if (netLoaded) { if (!acc[ply].ok[0] || !acc[ply].ok[1]) rawEval(p, ply); memcpy(a.v, acc[ply].v, sizeof a.v); a.ok[0] = a.ok[1] = true; }
                ss->move = 0; ss->cont = &contNull; keys.push_back(q.key); nodes++;
                int s = -search(q, -beta, -beta + 1, depth - r, ply + 1, !cut); keys.pop_back(); if (stop) return 0;
                if (s >= beta) {
                    if (s > MATED) s = beta;
                    if (depth < 14) return s;
                    // kiểm chứng để tránh zugzwang ở độ sâu lớn
                    Move sv = ss[-1].move; ss[-1].move = 0; int v = search(p, beta - 1, beta, depth - r, ply, false); ss[-1].move = sv; if (stop) return 0;
                    if (v >= beta) return s;
                }
            }
            int pb = beta + 180 - 50 * improving;
            if (depth >= 5 && std::abs(beta) < MATED - 300 && !(hit && e.depth >= depth - 3 && ts < pb)) { // ProbCut
                MoveList l; p.gen(l, true); int sc[256]; scoreMoves(p, l, sc, ttm, ply, true);
                for (int i = 0; i < l.n; i++) {
                    Move m = pick(l, sc, i); if (!p.see(m, pb - ss->eval) || !p.legal(m)) continue;
                    Position q = p; doMove(q, m, ply);
                    int s = -qsearch(q, -pb, -pb + 1, ply + 1); if (s >= pb && !stop) s = -search(q, -pb, -pb + 1, depth - 4, ply + 1, !cut);
                    keys.pop_back(); if (stop) return 0;
                    if (s >= pb) { store(p.key, s, raw, m, depth - 3, B_LOWER, ply); return s; }
                }
            }
        }
        MoveList l; p.gen(l, false); int sc[256]; scoreMoves(p, l, sc, ttm, ply, false);
        Move bm = 0, quiets[64], caps[32]; int nq = 0, nc = 0, cnt = 0, bs = -INF, old = alpha; bool skipQuiet = false;
        bool ttCap = ttm && isNoisy(ttm);
        for (int i = 0; i < l.n; i++) {
            Move m = pick(l, sc, i); if (m == excl || !p.legal(m)) continue;
            bool noisy = isNoisy(m); if (skipQuiet && !noisy) continue;
            int h = noisy ? capH(p, m) : quietHist(p, m, ply); cnt++;
            if (!root && bs > -MATED && p.hasNonPawn(p.stm)) {
                int lr = std::max(0, depth - lmrT[std::min(depth, 63)][std::min(cnt, 63)] + h / 12000);
                if (!noisy) {
                    if (!pvNode && !chk && cnt > (4 + depth * depth) / (improving ? 1 : 2)) { skipQuiet = true; continue; }
                    if (!chk && lr <= 8 && ss->eval + 110 + 90 * lr <= alpha) { skipQuiet = true; continue; }
                    if (lr <= 4 && h < -4500 * depth) continue;
                    if (!p.see(m, -25 * lr * lr)) continue;
                } else if (sc[i] < 0 && depth <= 9 && !p.see(m, -90 * depth - h / 64)) continue;
            }
            int ext = 0;
            if (!root && m == ttm && !excl && depth >= 7 && e.depth >= depth - 3 && (bound & B_LOWER) && std::abs(ts) < MATED && ply < 2 * rootDepth) {
                int sb = ts - depth * 2; ss->excluded = m;
                int s = search(p, sb - 1, sb, (depth - 1) / 2, ply, cut); ss->excluded = 0; if (stop) return 0;
                if (s < sb) ext = !pvNode && s < sb - 20 ? 2 : 1;
                else if (sb >= beta) return sb;
                else if (ts >= beta || cut) ext = -1;
            }
            U64 before = nodes; Position q = p; doMove(q, m, ply);
            int nd = depth - 1 + ext, s = 0;
            if (depth >= 2 && cnt > 1 + pvNode * 1 + root) {
                int r;
                if (!noisy) { r = lmrT[std::min(depth, 63)][std::min(cnt, 63)] - h / 9000 + ttCap; }
                else r = lmrT[std::min(depth, 63)][std::min(cnt, 63)] / 2 - h / 8000;
                r += !pvNode && cut ? 1 + !noisy : 0; r += !improving; r -= pvNode; r -= q.inCheck(); r -= m == ss->killer;
                int rd = std::clamp(nd - r, 1, std::max(1, nd));
                s = -search(q, -alpha - 1, -alpha, rd, ply + 1, true);
                if (s > alpha && rd < nd) { nd += s > bs + 50 && !root; nd -= s < bs + 8 && !root; if (rd < nd) s = -search(q, -alpha - 1, -alpha, nd, ply + 1, !cut); }
            } else if (!pvNode || cnt > 1) s = -search(q, -alpha - 1, -alpha, nd, ply + 1, !cut);
            if (pvNode && (cnt == 1 || s > alpha)) s = -search(q, -beta, -alpha, nd, ply + 1, false);
            keys.pop_back(); if (stop) return 0;
            if (root) rootNodes[m] += nodes - before;
            if (s > bs) {
                bs = s;
                if (s > alpha) {
                    bm = m; alpha = s;
                    if (pvNode) { pv[ply][0] = m; memcpy(pv[ply] + 1, pv[ply + 1], pvLen[ply + 1] * sizeof(Move)); pvLen[ply] = std::min(pvLen[ply + 1] + 1, MAXPLY); }
                    if (root) { best = m; }
                    if (s >= beta) break;
                }
            }
            if (m != bm) { if (noisy) { if (nc < 32) caps[nc++] = m; } else if (nq < 64) quiets[nq++] = m; }
        }
        if (!cnt) return excl ? alpha : chk ? -MATE + ply : 0;
        if (bs == -INF) return alpha; // mọi nước đều bị tỉa (không xảy ra vì bs > -MATED mới tỉa)
        if (bs >= beta) {
            int b = std::min(280 * depth - 200, 2200);
            if (!isNoisy(bm)) {
                ss->killer = bm;
                auto up = [&](Move m, int v) { int pc = p.board[from(m)], t = to(m); grav(hist[p.stm][from(m)][t], v); for (int k : {1, 2, 4}) if (ss[-k].move) grav((*ss[-k].cont)[pc][t], v); };
                up(bm, b); for (int i = 0; i < nq; i++) up(quiets[i], -b);
            } else grav(capH(p, bm), b);
            for (int i = 0; i < nc; i++) grav(capH(p, caps[i]), -b);
        }
        int bd = bs >= beta ? B_LOWER : bs > old ? B_EXACT : B_UPPER;
        if (!excl) {
            if (!chk && (!bm || !isNoisy(bm)) && std::abs(bs) < MATED && !(bd == B_LOWER && bs <= ss->eval) && !(bd == B_UPPER && bs >= ss->eval)) updateCorr(p, bs - ss->eval, depth);
            store(p.key, bs, raw, bm, depth, bd, ply);
        }
        return bs;
    }

    // hist: khoá của các thế trước p trong ván (không gồm p)
    Move go(const Position& p, const std::vector<U64>& game, const Limits& L) { prepare(L); tt.age = (tt.age + 1) & 63; return think(p, game); }
    void prepare(const Limits& L) { lim = L; t0 = nowMs(); nodes = 0; stop = false; }
    U64 totalNodes() const { if (!team) return nodes; U64 n = 0; for (auto& s : *team) n += s->nodes; return n; }
    Move think(const Position& p, const std::vector<U64>& game) {
        keys = game; keys.push_back(p.key); rootKeys = game.size();
        for (auto& s : stk) s = {0, 0, 0, NOVAL, &contNull};
        memset(rootNodes, 0, sizeof rootNodes); acc[0].ok[0] = acc[0].ok[1] = false; acc[0].refresh[0] = acc[0].refresh[1] = true;
        MoveList l; p.legalMoves(l); best = 0; bestScore = 0; if (!l.n) return 0;
        Move done = l.m[0]; int stable = 0;
        for (int d = 1; d <= lim.depth; d++) {
            int w = 18, a = -INF, b = INF, s, rd = d; rootDepth = d; best = d > 1 ? done : 0;
            if (d >= 5) { a = std::max(-INF, bestScore - w); b = std::min(INF, bestScore + w); }
            while (true) {
                s = search(p, a, b, std::max(rd, 1), 0, false); if (stop) break;
                if (s <= a) { b = (a + b) / 2; a = std::max(-INF, s - w); rd = d; } else if (s >= b) { b = std::min(INF, s + w); if (rd > d - 3) rd--; } else break;
                w += w / 2; if (w > 600) { a = -INF; b = INF; }
            }
            if (stop) { if (best && d > 1) done = best; break; }
            stable = best == done ? stable + 1 : 0; done = best; bestScore = s;
            double ms = nowMs() - t0;
            if (lim.print) {
                printf("info depth %d score ", d);
                if (std::abs(s) > MATED) printf("mate %d", s > 0 ? (MATE - s + 1) / 2 : -(MATE + s) / 2); else printf("cp %d", s);
                U64 total = totalNodes();
                printf(" nodes %llu time %d nps %llu pv", (unsigned long long)total, (int)ms, (unsigned long long)(total / std::max(ms, 0.1) * 1000));
                for (int i = 0; i < pvLen[0]; i++) printf(" %s", moveStr(pv[0][i]).c_str());
                printf("\n"); fflush(stdout);
            }
            if (nodes >= lim.softNodes) break;
            if (lim.soft < 1e17) {
                double f = (1.6 - double(rootNodes[done]) / std::max<U64>(nodes, 1)) * 1.35 * (1.25 - 0.05 * std::min(stable, 8));
                if (ms >= lim.soft * f || (l.n == 1 && d >= 8)) break;
            }
        }
        return best = done;
    }
};

// Luồng có ngăn xếp 8 MB: mặc định của macOS chỉ 512 KB, không đủ cho đệ quy sâu.
struct Worker {
    std::function<void()> f;
#ifdef _WIN32
    std::thread t;
    explicit Worker(std::function<void()> g) : f(std::move(g)), t([this] { f(); }) {}
    ~Worker() { t.join(); }
#else
    pthread_t t; bool ok;
    explicit Worker(std::function<void()> g) : f(std::move(g)) {
        pthread_attr_t a; pthread_attr_init(&a); pthread_attr_setstacksize(&a, 8 << 20);
        ok = !pthread_create(&t, &a, [](void* w) -> void* { ((Worker*)w)->f(); return nullptr; }, this); pthread_attr_destroy(&a);
    }
    ~Worker() { if (ok) pthread_join(t, nullptr); }
#endif
    Worker(const Worker&) = delete;
};

// Lazy SMP: mọi luồng cùng tìm từ thế gốc và chia sẻ kết quả qua bảng băm; luồng 0 quyết định thời gian và nước đi.
struct Pool {
    std::shared_ptr<TT> tt = std::make_shared<TT>(); std::vector<std::unique_ptr<Searcher>> s;
    explicit Pool(size_t kb) { tt->resize(kb); setThreads(1); }
    void setThreads(int n) { s.resize(std::min<size_t>(s.size(), n)); while ((int)s.size() < n) s.push_back(std::make_unique<Searcher>(tt)); s[0]->team = &s; }
    void clear() { tt->clear(); for (auto& x : s) x->clearHistory(); }
    Move go(const Position& p, const std::vector<U64>& game, Limits L) {
        const U64 n = s.size();
        if (L.hardNodes != ~0ULL) { L.softNodes = std::max<U64>(1, L.softNodes / n); L.hardNodes = std::max<U64>(1, L.hardNodes / n); }
        Limits helper; tt->age = (tt->age + 1) & 63;
        for (size_t i = 0; i < n; i++) s[i]->prepare(i ? helper : L);
        std::vector<std::unique_ptr<Worker>> w;
        for (size_t i = 1; i < n; i++) w.push_back(std::make_unique<Worker>([&, i] { s[i]->think(p, game); }));
        Move m = s[0]->think(p, game);
        for (size_t i = 1; i < n; i++) s[i]->stop = true;
        return m; // w bị huỷ ở đây nên đợi các luồng phụ dừng hẳn
    }
};
