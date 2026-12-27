// Luật cờ: bitboard, sinh nước đi, make (copy-make), SEE.
#pragma once
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <sstream>
#include <vector>
typedef uint64_t U64;
enum { WHITE, BLACK };
enum { P, N, B, R, Q, K };
constexpr int EMPTY = 12;               // mã quân = loại + 6 * màu
inline int ptOf(int pc) { return pc % 6; }
inline int lsb(U64 b) { return __builtin_ctzll(b); }
inline int popLsb(U64& b) { int s = lsb(b); b &= b - 1; return s; }
inline int popcnt(U64 b) { return __builtin_popcountll(b); }

// ---- Nước đi: 6 bit from, 6 bit to, 4 bit cờ ----
typedef uint16_t Move;
enum { QUIET, DOUBLE, OO, OOO, CAPTURE, EP, PROMO = 8 };
inline Move mk(int f, int t, int fl) { return f | t << 6 | fl << 12; }
inline int from(Move m) { return m & 63; }
inline int to(Move m) { return m >> 6 & 63; }
inline int flag(Move m) { return m >> 12; }
inline bool isCap(Move m) { return flag(m) & 4; }
inline bool isPromo(Move m) { return flag(m) & 8; }
inline int promoPt(Move m) { return (flag(m) & 3) + N; }
inline bool isNoisy(Move m) { return isCap(m) || (isPromo(m) && promoPt(m) == Q); }

struct Rng {
    U64 s;
    explicit Rng(U64 seed) : s(seed) {}
    U64 next() { U64 z = (s += 0x9e3779b97f4a7c15ULL); z = (z ^ z >> 30) * 0xbf58476d1ce4e5b9ULL; z = (z ^ z >> 27) * 0x94d049bb133111ebULL; return z ^ z >> 31; }
};

// ---- Bảng tấn công ----
inline U64 pawnAtt[2][64], knightAtt[64], kingAtt[64], between_[64][64], line_[64][64];
struct Magic { U64 mask, magic; U64* tab; int shift; };
inline Magic bMag[64], rMag[64];
inline U64 bTab[5248], rTab[102400];
inline U64 zPiece[12][64], zCastle[16], zEp[64], zStm;
inline uint8_t castleMask[64];

inline U64 slide(int s, U64 occ, bool diag) {
    static const int D[2][4][2] = {{{1,0},{-1,0},{0,1},{0,-1}}, {{1,1},{1,-1},{-1,1},{-1,-1}}};
    U64 r = 0;
    for (auto& d : D[diag])
        for (int f = (s & 7) + d[0], k = (s >> 3) + d[1]; f >= 0 && f < 8 && k >= 0 && k < 8; f += d[0], k += d[1]) {
            r |= 1ULL << (k * 8 + f);
            if (occ >> (k * 8 + f) & 1) break;
        }
    return r;
}
inline U64 bishopAtt(int s, U64 o) { auto& m = bMag[s]; return m.tab[((o & m.mask) * m.magic) >> m.shift]; }
inline U64 rookAtt(int s, U64 o) { auto& m = rMag[s]; return m.tab[((o & m.mask) * m.magic) >> m.shift]; }

inline void initMagics(Magic* mag, U64* tab, bool diag) {
    Rng rng(diag ? 728 : 10316);
    std::vector<U64> occs(4096), refs(4096); std::vector<int> epoch(4096, 0); int ep = 0;
    for (int s = 0; s < 64; s++) {
        U64 edges = ((0xFFULL | 0xFFULL << 56) & ~(0xFFULL << (s & 56))) | ((0x0101010101010101ULL | 0x8080808080808080ULL) & ~(0x0101010101010101ULL << (s & 7)));
        Magic& m = mag[s];
        m.mask = slide(s, 0, diag) & ~edges;
        int bits = popcnt(m.mask), n = 1 << bits; m.shift = 64 - bits; m.tab = tab; tab += n;
        U64 b = 0;
        for (int i = 0; i < n; i++) { occs[i] = b; refs[i] = slide(s, b, diag); b = (b - m.mask) & m.mask; }
        for (bool ok = false; !ok;) {
            do m.magic = rng.next() & rng.next() & rng.next(); while (popcnt((m.mask * m.magic) >> 56) < 6);
            ok = true; ep++;
            for (int i = 0; i < n; i++) {
                unsigned x = (occs[i] * m.magic) >> m.shift;
                if (epoch[x] != ep) { epoch[x] = ep; m.tab[x] = refs[i]; }
                else if (m.tab[x] != refs[i]) { ok = false; break; }
            }
        }
    }
}
inline void initTables() {
    initMagics(bMag, bTab, true); initMagics(rMag, rTab, false);
    Rng r(20250525);
    for (auto& a : zPiece) for (auto& x : a) x = r.next();
    for (auto& x : zCastle) x = r.next();
    for (auto& x : zEp) x = r.next();
    zStm = r.next();
    for (int s = 0; s < 64; s++) {
        int f = s & 7, k = s >> 3;
        auto add = [&](U64& b, int df, int dk) { int x = f + df, y = k + dk; if (x >= 0 && x < 8 && y >= 0 && y < 8) b |= 1ULL << (y * 8 + x); };
        add(pawnAtt[0][s], -1, 1); add(pawnAtt[0][s], 1, 1); add(pawnAtt[1][s], -1, -1); add(pawnAtt[1][s], 1, -1);
        for (int a : {-2,-1,1,2}) for (int b : {-2,-1,1,2}) if (abs(a) != abs(b)) add(knightAtt[s], a, b);
        for (int a = -1; a <= 1; a++) for (int b = -1; b <= 1; b++) if (a || b) add(kingAtt[s], a, b);
        castleMask[s] = 15;
    }
    castleMask[0] &= ~2; castleMask[7] &= ~1; castleMask[4] &= ~3; castleMask[56] &= ~8; castleMask[63] &= ~4; castleMask[60] &= ~12;
    for (int a = 0; a < 64; a++) for (int b = 0; b < 64; b++) if (a != b) for (bool d : {false, true})
        if (slide(a, 0, d) >> b & 1) {
            between_[a][b] = slide(a, 1ULL << b, d) & slide(b, 1ULL << a, d);
            line_[a][b] = (slide(a, 0, d) & slide(b, 0, d)) | 1ULL << a | 1ULL << b;
        }
}

struct MoveList { Move m[256]; int n = 0; void add(Move x) { m[n++] = x; } };
// Thay đổi quân trên bàn, dùng để cập nhật accumulator của mạng.
struct Dirty { uint8_t addPc[2], addSq[2], subPc[2], subSq[2]; int nAdd = 0, nSub = 0; };

struct Position {
    U64 pcs[6], col[2], key, pawnKey, npKey[2], checkers, pinned;
    uint8_t board[64], stm, ep, castle; // castle: 1 K, 2 Q, 4 k, 8 q
    uint16_t half, full;

    U64 occ() const { return col[0] | col[1]; }
    U64 pc(int c, int t) const { return col[c] & pcs[t]; }
    int king(int c) const { return lsb(pc(c, K)); }
    bool hasNonPawn(int c) const { return col[c] & ~(pcs[P] | pcs[K]); }
    void toggleKey(int p, int s) { key ^= zPiece[p][s]; if (ptOf(p) == P) pawnKey ^= zPiece[p][s]; else npKey[p >= 6] ^= zPiece[p][s]; }
    void put(int p, int s) { pcs[ptOf(p)] |= 1ULL << s; col[p >= 6] |= 1ULL << s; board[s] = p; toggleKey(p, s); }
    void rem(int s) { int p = board[s]; pcs[ptOf(p)] ^= 1ULL << s; col[p >= 6] ^= 1ULL << s; board[s] = EMPTY; toggleKey(p, s); }

    U64 attackers(int s, U64 o) const {
        return (pawnAtt[1][s] & pc(0, P)) | (pawnAtt[0][s] & pc(1, P)) | (knightAtt[s] & pcs[N]) | (kingAtt[s] & pcs[K])
             | (bishopAtt(s, o) & (pcs[B] | pcs[Q])) | (rookAtt(s, o) & (pcs[R] | pcs[Q]));
    }
    void update() {
        int k = king(stm), them = stm ^ 1;
        checkers = attackers(k, occ()) & col[them];
        pinned = 0;
        U64 sn = ((bishopAtt(k, 0) & (pcs[B] | pcs[Q])) | (rookAtt(k, 0) & (pcs[R] | pcs[Q]))) & col[them];
        while (sn) { U64 b = between_[k][popLsb(sn)] & occ(); if (popcnt(b) == 1) pinned |= b & col[stm]; }
    }
    bool inCheck() const { return checkers; }

    void setFen(const std::string& fen) {
        memset(this, 0, sizeof *this); memset(board, EMPTY, 64); ep = 64; full = 1;
        std::istringstream ss(fen); std::string b, s, c, e; int h = 0, f = 1;
        ss >> b >> s >> c >> e >> h >> f; half = h; full = f;
        int sq = 56;
        for (char ch : b) {
            if (ch == '/') sq -= 16; else if (ch >= '1' && ch <= '8') sq += ch - '0';
            else { put(std::string("PNBRQKpnbrqk").find(ch), sq); sq++; }
        }
        stm = s == "b"; if (stm) key ^= zStm;
        for (char ch : c) { if (ch == 'K') castle |= 1; if (ch == 'Q') castle |= 2; if (ch == 'k') castle |= 4; if (ch == 'q') castle |= 8; }
        key ^= zCastle[castle];
        if (e.size() == 2) { int x = (e[1] - '1') * 8 + e[0] - 'a'; if (pawnAtt[stm ^ 1][x] & pc(stm, P)) { ep = x; key ^= zEp[x]; } }
        update();
    }
    std::string fen() const {
        std::string r;
        for (int k = 7; k >= 0; k--) {
            int e = 0;
            for (int f = 0; f < 8; f++) { int p = board[k * 8 + f]; if (p == EMPTY) e++; else { if (e) r += '0' + e; e = 0; r += "PNBRQKpnbrqk"[p]; } }
            if (e) r += '0' + e;
            if (k) r += '/';
        }
        r += stm ? " b " : " w ";
        if (!castle) r += '-'; for (int i = 0; i < 4; i++) if (castle >> i & 1) r += "KQkq"[i];
        r += ' '; if (ep < 64) { r += 'a' + (ep & 7); r += '1' + (ep >> 3); } else r += '-';
        return r + " " + std::to_string(half) + " " + std::to_string(full);
    }

    void gen(MoveList& l, bool noisyOnly) const {
        int us = stm, them = us ^ 1; U64 o = occ(), en = col[them];
        int k = king(us);
        U64 tgt = noisyOnly ? en : ~col[us];
        auto push = [&](int f, U64 a) { while (a) { int t = popLsb(a); l.add(mk(f, t, en >> t & 1 ? CAPTURE : QUIET)); } };
        push(k, kingAtt[k] & tgt);
        if (popcnt(checkers) > 1) return;
        U64 evade = checkers ? between_[k][lsb(checkers)] | checkers : ~0ULL;
        // Tốt
        int up = us ? -8 : 8; U64 last = us ? 0xFFULL : 0xFFULL << 56, dbl = us ? 0xFFULL << 48 : 0xFF00ULL;
        for (U64 b = pc(us, P); b;) {
            int f = popLsb(b), t = f + up;
            if (!(o >> t & 1)) {
                if (last >> t & 1) { if (evade >> t & 1) { l.add(mk(f, t, PROMO + 3)); if (!noisyOnly) for (int i = 0; i < 3; i++) l.add(mk(f, t, PROMO + i)); } }
                else if (!noisyOnly) {
                    if (evade >> t & 1) l.add(mk(f, t, QUIET));
                    if ((dbl >> f & 1) && !(o >> (t + up) & 1) && (evade >> (t + up) & 1)) l.add(mk(f, t + up, DOUBLE));
                }
            }
            for (U64 a = pawnAtt[us][f] & en & evade; a;) {
                int x = popLsb(a);
                if (last >> x & 1) { l.add(mk(f, x, PROMO + CAPTURE + 3)); if (!noisyOnly) for (int i = 0; i < 3; i++) l.add(mk(f, x, PROMO + CAPTURE + i)); }
                else l.add(mk(f, x, CAPTURE));
            }
            if (ep < 64 && (pawnAtt[us][f] >> ep & 1)) l.add(mk(f, ep, EP));
        }
        tgt &= evade;
        for (U64 b = pc(us, N) & ~pinned; b;) { int f = popLsb(b); push(f, knightAtt[f] & tgt); }
        for (U64 b = pc(us, B) | pc(us, Q); b;) { int f = popLsb(b); push(f, bishopAtt(f, o) & tgt); }
        for (U64 b = pc(us, R) | pc(us, Q); b;) { int f = popLsb(b); push(f, rookAtt(f, o) & tgt); }
        if (!noisyOnly && !checkers) {
            int s = us ? 56 : 0, sh = us * 2;
            if ((castle >> sh & 1) && !(o & (3ULL << (s + 5))) && !(attackers(s + 5, o) & en)) l.add(mk(s + 4, s + 6, OO));
            if ((castle >> sh & 2) && !(o & (7ULL << (s + 1))) && !(attackers(s + 3, o) & en)) l.add(mk(s + 4, s + 2, OOO));
        }
    }
    // Kiểm tra nốt điều kiện hợp lệ cho nước do gen() sinh ra.
    bool legal(Move m) const {
        int f = from(m), t = to(m), k = king(stm); U64 en = col[stm ^ 1];
        if (f == k) return !(attackers(t, occ() ^ 1ULL << f) & en);
        if (flag(m) == EP) {
            U64 cap = 1ULL << (t ^ 8), o = (occ() ^ 1ULL << f ^ cap) | 1ULL << t;
            return !(attackers(k, o) & en & ~cap);
        }
        return !(pinned >> f & 1) || (line_[k][f] >> t & 1);
    }
    void legalMoves(MoveList& l) const { MoveList a; gen(a, false); for (int i = 0; i < a.n; i++) if (legal(a.m[i])) l.add(a.m[i]); }

    void make(Move m, Dirty* d = nullptr) {
        int f = from(m), t = to(m), fl = flag(m), p = board[f], us = stm;
        Dirty tmp; if (!d) d = &tmp; d->nAdd = d->nSub = 0;
        auto sub = [&](int s) { d->subPc[d->nSub] = board[s]; d->subSq[d->nSub++] = s; rem(s); };
        auto add = [&](int q, int s) { d->addPc[d->nAdd] = q; d->addSq[d->nAdd++] = s; put(q, s); };
        if (ep < 64) { key ^= zEp[ep]; ep = 64; }
        half++; if (ptOf(p) == P) half = 0;
        if (fl & 4) { half = 0; if (fl == EP) { sub(f); sub(t ^ 8); } else { sub(f); sub(t); } } else sub(f);
        add(isPromo(m) ? promoPt(m) + 6 * us : p, t);
        if (fl == OO) { sub(t + 1); add(R + 6 * us, t - 1); }
        else if (fl == OOO) { sub(t - 2); add(R + 6 * us, t + 1); }
        else if (fl == DOUBLE) { int e = (f + t) / 2; if (pawnAtt[us][e] & pc(us ^ 1, P)) { ep = e; key ^= zEp[e]; } }
        key ^= zCastle[castle]; castle &= castleMask[f] & castleMask[t]; key ^= zCastle[castle];
        stm ^= 1; key ^= zStm; full += us; update();
    }
    void makeNull() { if (ep < 64) { key ^= zEp[ep]; ep = 64; } half++; stm ^= 1; key ^= zStm; update(); }

    bool insufficient() const { return !(pcs[P] | pcs[R] | pcs[Q]) && popcnt(occ()) <= 3; }

    bool see(Move m, int thr) const {
        static const int V[7] = {100, 320, 330, 500, 950, 0, 0};
        int f = from(m), t = to(m), fl = flag(m);
        if (fl == OO || fl == OOO) return thr <= 0;
        int gain = fl == EP ? V[P] : board[t] == EMPTY ? 0 : V[ptOf(board[t])], next = ptOf(board[f]);
        if (isPromo(m)) { next = promoPt(m); gain += V[next] - V[P]; }
        int bal = gain - thr; if (bal < 0) return false;
        bal -= V[next]; if (next != K && bal >= 0) return true;
        if (next == K) bal = gain - thr;
        U64 o = (occ() ^ 1ULL << f) | 1ULL << t; if (fl == EP) o ^= 1ULL << (t ^ 8);
        U64 att = attackers(t, o) & o, diag = pcs[B] | pcs[Q], orth = pcs[R] | pcs[Q]; int side = stm ^ 1;
        if (next == K) return !(att & col[side]) ;
        while (true) {
            U64 mine = att & col[side]; if (!mine) break;
            int pt = P; while (!(mine & pcs[pt])) pt++;
            o ^= 1ULL << lsb(mine & pcs[pt]);
            if (pt == P || pt == B || pt == Q) att |= bishopAtt(t, o) & diag;
            if (pt == R || pt == Q) att |= rookAtt(t, o) & orth;
            att &= o; side ^= 1;
            bal = -bal - 1 - V[pt];
            if (bal >= 0) { if (pt == K && (att & col[side])) side ^= 1; break; }
        }
        return side != stm;
    }
};

inline std::string moveStr(Move m) {
    if (!m) return "0000";
    std::string s; for (int x : {from(m), to(m)}) { s += 'a' + (x & 7); s += '1' + (x >> 3); }
    if (isPromo(m)) s += "nbrq"[promoPt(m) - N];
    return s;
}
inline Move parseMove(const Position& p, const std::string& s) {
    MoveList l; p.legalMoves(l); for (int i = 0; i < l.n; i++) if (moveStr(l.m[i]) == s) return l.m[i];
    return 0;
}
inline const std::string STARTPOS = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";
