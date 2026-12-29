// [BulletOu] 利きの組 (Threat) の入力特徴量。学習器 BulletOu の `shogi_halfka_hm_threat.rs`
// (rshogi 仕様、ThreatProfile Full、216,720 次元) と同じ index を計算する。
//
// 特徴: 玉以外の駒 A の (遮りを考えた) 利きの中に玉以外の駒 B がある組。
// index = pair_base[攻め側][攻め駒][受け側][受け駒] + from_offset[pattern][from] + attack_order[pattern][from][to]
//  - 攻め側・受け側: 視点の側の駒なら 0、相手の駒なら 1
//  - 駒の種類 (ThreatClass): 歩 0, 香 1, 桂 2, 銀 3, 金と成駒 4, 角 5, 飛 6, 馬 7, 竜 8
//  - 升は視点の向き (後手視点なら 180 度回す) にそろえ、視点側の玉が 6〜9 筋なら左右反転する (HalfKA_hm2 と同じ)
//  - pattern: 方向のある駒 (歩・香・桂・銀・金) は向きを考えた色が後手なら 9 + 種類、それ以外は種類
//  - from_offset / attack_order は空き盤面の利き (升の番号の昇順) で数える
//
// 局面の利きの組は「生の鍵」(from, to, 攻め駒, 受け駒) の昇順の列で持ち、視点ごとの index は鍵から計算する。

#ifndef CLASSIC_NNUE_FEATURES_THREAT_HM2_H_INCLUDED
#define CLASSIC_NNUE_FEATURES_THREAT_HM2_H_INCLUDED

#include "../../../config.h"

#if defined(EVAL_SFNN) && defined(NNUE_THREAT_FEATURES)

#include "../../../types.h"
#include "../../../bitboard.h"
#include "../../../position.h"

#include <array>
#include <cstdint>
#include <cassert>

namespace YaneuraOu {
namespace Eval::NNUE::Features {

struct ThreatHm2 {
    static constexpr int kNumClasses  = 9;
    static constexpr int kNumPatterns = 14;
    static constexpr int kNumPairs    = 2 * kNumClasses * 2 * kNumClasses;  // 324
#if !defined(NNUE_THREAT_PROFILE)
#define NNUE_THREAT_PROFILE 0
#endif
    // 学習器の ThreatProfile と同じ: 0 = Full (216,720)、10 = CrossSide (相手の駒への利きだけ、同種の組は除く、96,320)
    static constexpr int kProfile = NNUE_THREAT_PROFILE;
    static_assert(kProfile == 0 || kProfile == 10, "unsupported NNUE_THREAT_PROFILE");
    static constexpr u32 kBaseDimensions = kProfile == 10 ? 96320 : 216720;
#if defined(NNUE_THREAT_DEFENDED)
    // [BulletOu] 守られているかの印: [守られていない kBaseDimensions][守られている kBaseDimensions]。
    // 受け駒の升に受け駒と同じ側の駒 (玉を含む、遮りを考えた利き) が利いていれば後半の行。学習器の `--threat-defended`。
    static_assert(kProfile == 10, "NNUE_THREAT_DEFENDED is only for CrossSide");
    static constexpr u32 kCoreDimensions = 2 * kBaseDimensions;
#else
    static constexpr u32 kCoreDimensions = kBaseDimensions;
#endif
#if defined(NNUE_THREAT_KINGZONE)
    // [BulletOu] TKZ (飛び駒の玉周りへの利き): 香・角・飛・馬・竜の (遮りを考えた) 利きが相手の玉の 3x3 (玉の升を含む) に入る升ごと。
    // index = kCoreDimensions + ((攻め側 * 5 + 種類) * 81 + 攻め駒の升) * 9 + 位置 (視点の向きにそろえ左右反転した升で
    // (利き先の筋 - 玉の筋 + 1) * 3 + (利き先の段 - 玉の段 + 1))。学習器の `--threat-kingzone` (`for_each_kingzone_pair`)。
    static_assert(kProfile == 10, "NNUE_THREAT_KINGZONE is only for CrossSide");
    static constexpr u32 kKingZoneDimensions = 2 * 5 * 81 * 9;  // 7290
    static constexpr u32 kDimensions = kCoreDimensions + kKingZoneDimensions;
#else
    static constexpr u32 kDimensions = kCoreDimensions;
#endif
    static constexpr bool excluded(int as, int ac, int ds, int dc) {
        return kProfile == 10 && (as == ds || ac == dc);
    }
    // 1 局面の利きの組の上限 (理論上の上限より十分大きい)。
    static constexpr int kMaxKeys = 384;

    // PieceType (1..14) -> ThreatClass。玉 (8) と未使用は -1。
    static constexpr int8_t kClassOf[16] = {-1, 0, 1, 2, 3, 5, 6, 4, -1, 4, 4, 4, 4, 7, 8, -1};

    struct Tables {
        u32 pair_base[kNumPairs];
        u32 from_offset[kNumPatterns][SQ_NB];
        u8 attack_order[kNumPatterns][SQ_NB][SQ_NB];
        Tables();
    };
    static const Tables& tables() {
        static const Tables t;
        return t;
    }

    static constexpr bool is_directional(int cls) { return cls <= 4; }

    // 生の鍵: (from << 17) | (to << 10) | (攻め駒 << 5) | 受け駒。from, to の昇順に並ぶ。
    static inline u32 make_key(Square from, Square to, Piece apc, Piece tpc) {
        return (u32(from) << 17) | (u32(to) << 10) | (u32(apc) << 5) | u32(tpc);
    }

    // 局面の利きの組を鍵の昇順で keys に書き、数を返す。
    static int collect_keys(const Position& pos, u32* keys) {
        const Bitboard occ = pos.pieces();
        const Square bk = pos.square<KING>(BLACK);
        const Square wk = pos.square<KING>(WHITE);
        Bitboard targets_all = occ;
        targets_all ^= Bitboard(bk);
        targets_all ^= Bitboard(wk);
        Bitboard froms = targets_all;
        int n = 0;
        while (froms) {
            const Square from = froms.pop();
            const Piece apc = pos.piece_on(from);
            Bitboard t = effects_from(apc, from, occ) & targets_all;
            if constexpr (kProfile == 10) {
                // 相手の駒だけ、同種の組は除く (視点によらない条件)
                t &= pos.pieces(~color_of(apc));
                const int ac = kClassOf[type_of(apc)];
                while (t) {
                    const Square to = t.pop();
                    const Piece tpc = pos.piece_on(to);
                    if (kClassOf[type_of(tpc)] == ac) continue;
                    keys[n++] = make_key(from, to, apc, tpc);
                }
            } else {
                while (t) {
                    const Square to = t.pop();
                    keys[n++] = make_key(from, to, apc, pos.piece_on(to));
                }
            }
        }
        // pop() の順が昇順でない場合に備えて挿入ソート (昇順ならほぼ O(n))。
        for (int i = 1; i < n; ++i) {
            const u32 k = keys[i];
            int j = i;
            while (j > 0 && keys[j - 1] > k) { keys[j] = keys[j - 1]; --j; }
            keys[j] = k;
        }
        return n;
    }

    // CrossSide 用の速い列挙 (鍵は昇順にしない。差分を使わない直接計算の経路だけで使う)。
    // 歩はビットボードでまとめて利きを求める (歩 -> 歩は同種なので除かれ、相手の歩以外だけが対象)。
    static int collect_keys_cross_unsorted(const Position& pos, u32* keys) {
        const Bitboard occ = pos.pieces();
        int n = 0;
        for (const Color c : COLOR) {
            const Color e = ~c;
            Bitboard enemies = pos.pieces(e);
            enemies ^= Bitboard(pos.square<KING>(e));
            const Bitboard pawns = pos.pieces(c, PAWN);
            const Piece my_pawn = make_piece(c, PAWN);
            Bitboard pt = pawnBbEffect(c, pawns) & enemies & ~pos.pieces(e, PAWN);
            while (pt) {
                const Square to = pt.pop();
                const Square from = c == BLACK ? Square(to + 1) : Square(to - 1);
                keys[n++] = make_key(from, to, my_pawn, pos.piece_on(to));
            }
#if defined(THREAT_CROSS_GENERIC)
            Bitboard others = pos.pieces(c) & ~pawns;
            others ^= Bitboard(pos.square<KING>(c));
            while (others) {
                const Square from = others.pop();
                const Piece apc = pos.piece_on(from);
                Bitboard t = effects_from(apc, from, occ) & enemies;
                const int ac = kClassOf[type_of(apc)];
                while (t) {
                    const Square to = t.pop();
                    const Piece tpc = pos.piece_on(to);
                    if (kClassOf[type_of(tpc)] == ac) continue;
                    keys[n++] = make_key(from, to, apc, tpc);
                }
            }
#else
            // 駒の種類ごとにまとめて列挙する (effects_from の分岐をなくす)。同種の組の除外はビットボードで行う。
            auto emit = [&](Square from, Bitboard t) {
                const Piece apc = pos.piece_on(from);
                while (t) {
                    const Square to = t.pop();
                    keys[n++] = make_key(from, to, apc, pos.piece_on(to));
                }
            };
            {
                const Bitboard tg = enemies & ~pos.pieces(e, LANCE);
                for (Bitboard b = pos.pieces(c, LANCE); b;) { const Square f = b.pop(); emit(f, lanceEffect(c, f, occ) & tg); }
            }
            {
                const Bitboard tg = enemies & ~pos.pieces(e, KNIGHT);
                for (Bitboard b = pos.pieces(c, KNIGHT); b;) { const Square f = b.pop(); emit(f, knightEffect(c, f) & tg); }
            }
            {
                const Bitboard tg = enemies & ~pos.pieces(e, SILVER);
                for (Bitboard b = pos.pieces(c, SILVER); b;) { const Square f = b.pop(); emit(f, silverEffect(c, f) & tg); }
            }
            {
                const Bitboard tg = enemies & ~pos.pieces(e, GOLDS);
                for (Bitboard b = pos.pieces(c, GOLDS); b;) { const Square f = b.pop(); emit(f, goldEffect(c, f) & tg); }
            }
            {
                const Bitboard tg = enemies & ~pos.pieces(e, BISHOP);
                for (Bitboard b = pos.pieces(c, BISHOP); b;) { const Square f = b.pop(); emit(f, bishopEffect(f, occ) & tg); }
            }
            {
                const Bitboard tg = enemies & ~pos.pieces(e, ROOK);
                for (Bitboard b = pos.pieces(c, ROOK); b;) { const Square f = b.pop(); emit(f, rookEffect(f, occ) & tg); }
            }
            {
                const Bitboard tg = enemies & ~pos.pieces(e, HORSE);
                for (Bitboard b = pos.pieces(c, HORSE); b;) { const Square f = b.pop(); emit(f, horseEffect(f, occ) & tg); }
            }
            {
                const Bitboard tg = enemies & ~pos.pieces(e, DRAGON);
                for (Bitboard b = pos.pieces(c, DRAGON); b;) { const Square f = b.pop(); emit(f, dragonEffect(f, occ) & tg); }
            }
#endif
        }
        return n;
    }

    // [差分を do_move で作る経路] 升 s1, s2 (s2 は SQ_NB なら無し) の変化で利きの組が変わりうる攻め駒の升:
    // その升にいる駒と、その升に利いている駒 (飛び駒の筋が通る・ふさがるものを含む)。玉は攻め駒にならないので除く。
    static Bitboard affected_attackers(const Position& pos, Square s1, Square s2) {
        const Bitboard occ = pos.pieces();
        Bitboard a = pos.attackers_to(s1, occ);
        if (pos.piece_on(s1) != NO_PIECE) a |= Bitboard(s1);
        if (s2 != SQ_NB) {
            a |= pos.attackers_to(s2, occ);
            if (pos.piece_on(s2) != NO_PIECE) a |= Bitboard(s2);
        }
        a &= occ;
        a &= ~Bitboard(pos.square<KING>(BLACK));
        a &= ~Bitboard(pos.square<KING>(WHITE));
        return a;
    }

    // 攻め駒の升の集合 attackers から出る利きの組の鍵を昇順で書き、数を返す (Profile の除外も適用)。
    static int collect_from(const Position& pos, Bitboard attackers, u32* keys) {
        const Bitboard occ = pos.pieces();
        Bitboard targets_all = occ;
        targets_all ^= Bitboard(pos.square<KING>(BLACK));
        targets_all ^= Bitboard(pos.square<KING>(WHITE));
        int n = 0;
        while (attackers) {
            const Square from = attackers.pop();
            const Piece apc = pos.piece_on(from);
            Bitboard t = effects_from(apc, from, occ) & targets_all;
            if constexpr (kProfile == 10) t &= pos.pieces(~color_of(apc));
            const int ac = kClassOf[type_of(apc)];
            while (t) {
                const Square to = t.pop();
                const Piece tpc = pos.piece_on(to);
                if (kProfile == 10 && kClassOf[type_of(tpc)] == ac) continue;
                keys[n++] = make_key(from, to, apc, tpc);
            }
        }
        for (int i = 1; i < n; ++i) {
            const u32 k = keys[i];
            int j = i;
            while (j > 0 && keys[j - 1] > k) { keys[j] = keys[j - 1]; --j; }
            keys[j] = k;
        }
        return n;
    }

    // 指し手の前後の鍵の列 (昇順) の差を dirty に書く (増えた組は bit31 を立てる)。入り切らなければ溢れの印。
    template <typename DirtyList>
    static void make_dirty(const u32* before, int nb, const u32* after, int na, DirtyList& d) {
        int i = 0, j = 0, n = 0;
        auto push = [&](u32 v) {
            if (n < DirtyList::kCapacity) d.v[n] = v;
            ++n;
        };
        while (i < nb && j < na) {
            if (before[i] == after[j]) { ++i; ++j; }
            else if (before[i] < after[j]) push(before[i++]);
            else push(after[j++] | 0x80000000u);
        }
        while (i < nb) push(before[i++]);
        while (j < na) push(after[j++] | 0x80000000u);
        d.n = n <= DirtyList::kCapacity ? u16(n) : DirtyList::kOverflow;
    }

    // 視点 perspective の玉が 6〜9 筋 (視点の向きで) なら左右反転する。
    static inline bool mirror_of(const Position& pos, Color perspective) {
        const Square k = pos.square<KING>(perspective);
        const Square kn = perspective == BLACK ? k : Inv(k);
        return int(file_of(kn)) >= 5;
    }

    // 鍵 -> 視点ごとの index (0..kDimensions)。
    static inline u32 index_of(u32 key, Color perspective, bool mirror) {
        key &= 0x7FFFFFFFu;
        const auto& T = tables();
        const Square from = Square((key >> 17) & 127);
        const Square to   = Square((key >> 10) & 127);
        const Piece apc   = Piece((key >> 5) & 31);
        const Piece tpc   = Piece(key & 31);
        const int ac = kClassOf[type_of(apc)];
        const int dc = kClassOf[type_of(tpc)];
        const Color acol = color_of(apc);
        const int as = acol == perspective ? 0 : 1;
        const int ds = color_of(tpc) == perspective ? 0 : 1;
        Square fn = perspective == BLACK ? from : Inv(from);
        Square tn = perspective == BLACK ? to : Inv(to);
        if (mirror) { fn = Mir(fn); tn = Mir(tn); }
        const Color oriented = perspective == BLACK ? acol : ~acol;
        const int pattern = (oriented == WHITE && is_directional(ac)) ? kNumClasses + ac : ac;
        return T.pair_base[as * 162 + ac * 18 + ds * 9 + dc] + T.from_offset[pattern][fn]
             + T.attack_order[pattern][fn][tn];
    }

    // [BulletOu] CrossSide の直接計算の速い経路 (NNUE_THREAT_FASTIDX): 鍵を作って index_of で分解する代わりに、
    // 列挙しながら両視点の index を表引きだけで書く。index は index_of(make_key(...), 視点, mirror) と同じ。
    struct FastTables {
        u32 base[COLOR_NB][32][32];  // [視点][攻め駒][受け駒] -> pair_base
        u8  pat[COLOR_NB][32];       // [視点][攻め駒] -> pattern
        u8  sq[COLOR_NB][2][SQ_NB];  // [視点][左右反転][升] -> 視点の向きにそろえた升
        FastTables();
    };
    static const FastTables& fast_tables() {
        static const FastTables t;
        return t;
    }

    static int collect_indices_cross(const Position& pos, const bool* mir, u32* idx_b, u32* idx_w) {
        const auto& T = tables();
        const auto& F = fast_tables();
        const u8* sqb = F.sq[BLACK][mir[BLACK]];
        const u8* sqw = F.sq[WHITE][mir[WHITE]];
        const Bitboard occ = pos.pieces();
        int n = 0;
#if defined(NNUE_THREAT_DEFENDED)
        // 側ごとの利き (玉を含む) を全部求めてから印を決めるので、受け駒の升と色を覚えておく。
        Bitboard att[COLOR_NB] = { kingEffect(pos.square<KING>(BLACK)), kingEffect(pos.square<KING>(WHITE)) };
        u8 tsq[kMaxKeys];
        u8 tcol[kMaxKeys];
#endif
        auto put = [&](Square from, Square to, Piece apc, Piece tpc) {
            const int pb = F.pat[BLACK][apc], pw = F.pat[WHITE][apc];
            const int fb = sqb[from], fw = sqw[from];
            idx_b[n] = F.base[BLACK][apc][tpc] + T.from_offset[pb][fb] + T.attack_order[pb][fb][sqb[to]];
            idx_w[n] = F.base[WHITE][apc][tpc] + T.from_offset[pw][fw] + T.attack_order[pw][fw][sqw[to]];
#if defined(NNUE_THREAT_DEFENDED)
            tsq[n] = u8(to);
            tcol[n] = u8(color_of(tpc));
#endif
            ++n;
        };
#if defined(NNUE_THREAT_DEFENDED)
        auto addatt = [&](Color c, const Bitboard& b) { att[c] |= b; };
#else
        auto addatt = [](Color, const Bitboard&) {};
#endif
        for (const Color c : COLOR) {
            const Color e = ~c;
            Bitboard enemies = pos.pieces(e);
            enemies ^= Bitboard(pos.square<KING>(e));
            const Piece my_pawn = make_piece(c, PAWN);
            const Bitboard pawn_eff = pawnBbEffect(c, pos.pieces(c, PAWN));
            addatt(c, pawn_eff);
            Bitboard pt = pawn_eff & enemies & ~pos.pieces(e, PAWN);
            while (pt) {
                const Square to = pt.pop();
                const Square from = c == BLACK ? Square(to + 1) : Square(to - 1);
                put(from, to, my_pawn, pos.piece_on(to));
            }
            auto emit = [&](Square from, Bitboard t) {
                if (!t) return;
                const Piece apc = pos.piece_on(from);
                while (t) {
                    const Square to = t.pop();
                    put(from, to, apc, pos.piece_on(to));
                }
            };
            {
                const Bitboard tg = enemies & ~pos.pieces(e, LANCE);
                for (Bitboard b = pos.pieces(c, LANCE); b;) { const Square f = b.pop(); { const Bitboard ef = lanceEffect(c, f, occ); addatt(c, ef); emit(f, ef & tg); } }
            }
            {
                const Bitboard tg = enemies & ~pos.pieces(e, KNIGHT);
                for (Bitboard b = pos.pieces(c, KNIGHT); b;) { const Square f = b.pop(); { const Bitboard ef = knightEffect(c, f); addatt(c, ef); emit(f, ef & tg); } }
            }
            {
                const Bitboard tg = enemies & ~pos.pieces(e, SILVER);
                for (Bitboard b = pos.pieces(c, SILVER); b;) { const Square f = b.pop(); { const Bitboard ef = silverEffect(c, f); addatt(c, ef); emit(f, ef & tg); } }
            }
            {
                const Bitboard tg = enemies & ~pos.pieces(e, GOLDS);
                for (Bitboard b = pos.pieces(c, GOLDS); b;) { const Square f = b.pop(); { const Bitboard ef = goldEffect(c, f); addatt(c, ef); emit(f, ef & tg); } }
            }
            {
                const Bitboard tg = enemies & ~pos.pieces(e, BISHOP);
                for (Bitboard b = pos.pieces(c, BISHOP); b;) { const Square f = b.pop(); { const Bitboard ef = bishopEffect(f, occ); addatt(c, ef); emit(f, ef & tg); } }
            }
            {
                const Bitboard tg = enemies & ~pos.pieces(e, ROOK);
                for (Bitboard b = pos.pieces(c, ROOK); b;) { const Square f = b.pop(); { const Bitboard ef = rookEffect(f, occ); addatt(c, ef); emit(f, ef & tg); } }
            }
            {
                const Bitboard tg = enemies & ~pos.pieces(e, HORSE);
                for (Bitboard b = pos.pieces(c, HORSE); b;) { const Square f = b.pop(); { const Bitboard ef = horseEffect(f, occ); addatt(c, ef); emit(f, ef & tg); } }
            }
            {
                const Bitboard tg = enemies & ~pos.pieces(e, DRAGON);
                for (Bitboard b = pos.pieces(c, DRAGON); b;) { const Square f = b.pop(); { const Bitboard ef = dragonEffect(f, occ); addatt(c, ef); emit(f, ef & tg); } }
            }
        }
#if defined(NNUE_THREAT_DEFENDED)
        for (int k = 0; k < n; ++k)
            if (att[tcol[k]] & Square(tsq[k])) {
                idx_b[k] += kBaseDimensions;
                idx_w[k] += kBaseDimensions;
            }
#endif
#if defined(NNUE_THREAT_KINGZONE)
        for (const Color c : COLOR) {
            const Square ke = pos.square<KING>(~c);
            const Bitboard zone = kingEffect(ke) | Bitboard(ke);
            const int kb = sqb[ke], kw = sqw[ke];
            const int sb = c == BLACK ? 0 : 1;  // 先手視点での攻め側
            auto zput = [&](int cls, Square f, Bitboard t) {
                const int fb = sqb[f], fw = sqw[f];
                const u32 baseb = kCoreDimensions + u32(((sb * 5 + cls) * 81 + fb) * 9);
                const u32 basew = kCoreDimensions + u32((((1 - sb) * 5 + cls) * 81 + fw) * 9);
                while (t) {
                    const Square to = t.pop();
                    const int tb = sqb[to], tw = sqw[to];
                    idx_b[n] = baseb + u32((tb / 9 - kb / 9 + 1) * 3 + (tb % 9 - kb % 9 + 1));
                    idx_w[n] = basew + u32((tw / 9 - kw / 9 + 1) * 3 + (tw % 9 - kw % 9 + 1));
                    ++n;
                }
            };
            for (Bitboard b = pos.pieces(c, LANCE); b;) { const Square f = b.pop(); zput(0, f, lanceEffect(c, f, occ) & zone); }
            for (Bitboard b = pos.pieces(c, BISHOP); b;) { const Square f = b.pop(); zput(1, f, bishopEffect(f, occ) & zone); }
            for (Bitboard b = pos.pieces(c, ROOK); b;) { const Square f = b.pop(); zput(2, f, rookEffect(f, occ) & zone); }
            for (Bitboard b = pos.pieces(c, HORSE); b;) { const Square f = b.pop(); zput(3, f, horseEffect(f, occ) & zone); }
            for (Bitboard b = pos.pieces(c, DRAGON); b;) { const Square f = b.pop(); zput(4, f, dragonEffect(f, occ) & zone); }
        }
#endif
        return n;
    }
};

// 空き盤面の利き (学習器の attacks_empty_board と同じ。升 = file*9 + rank、先手の前は rank が減る向き)。
// 返り値は利き先の升の数、out は昇順。
inline int threat_attacks_empty_board(int cls, Color c, int from, int* out) {
    int n = 0;
    const int f = from / 9, r = from % 9;
    const int fw = c == BLACK ? -1 : 1;
    auto add = [&](int ff, int rr) {
        if (ff >= 0 && ff < 9 && rr >= 0 && rr < 9) out[n++] = ff * 9 + rr;
    };
    auto slide = [&](int df, int dr) {
        int ff = f + df, rr = r + dr;
        while (ff >= 0 && ff < 9 && rr >= 0 && rr < 9) { out[n++] = ff * 9 + rr; ff += df; rr += dr; }
    };
    switch (cls) {
    case 0: add(f, r + fw); break;                                  // 歩
    case 1: slide(0, fw); break;                                    // 香
    case 2: add(f - 1, r + 2 * fw); add(f + 1, r + 2 * fw); break;  // 桂
    case 3:                                                         // 銀
        add(f - 1, r + fw); add(f, r + fw); add(f + 1, r + fw); add(f - 1, r - fw); add(f + 1, r - fw); break;
    case 4:                                                         // 金・成駒
        add(f - 1, r + fw); add(f, r + fw); add(f + 1, r + fw); add(f - 1, r); add(f + 1, r); add(f, r - fw); break;
    case 5: slide(-1, -1); slide(-1, 1); slide(1, -1); slide(1, 1); break;  // 角
    case 6: slide(-1, 0); slide(1, 0); slide(0, -1); slide(0, 1); break;    // 飛
    case 7:                                                                 // 馬
        slide(-1, -1); slide(-1, 1); slide(1, -1); slide(1, 1);
        add(f - 1, r); add(f + 1, r); add(f, r - 1); add(f, r + 1); break;
    case 8:                                                                 // 竜
        slide(-1, 0); slide(1, 0); slide(0, -1); slide(0, 1);
        add(f - 1, r - 1); add(f - 1, r + 1); add(f + 1, r - 1); add(f + 1, r + 1); break;
    }
    for (int i = 1; i < n; ++i) {
        const int k = out[i];
        int j = i;
        while (j > 0 && out[j - 1] > k) { out[j] = out[j - 1]; --j; }
        out[j] = k;
    }
    return n;
}

inline ThreatHm2::Tables::Tables() {
    // 色ごとの空き盤面の利きの総数 (先手の向きで数える。後手も対称で同じ)
    u32 attacks_per_color[kNumClasses];
    int buf[40];
    for (int cls = 0; cls < kNumClasses; ++cls) {
        u32 total = 0;
        for (int sq = 0; sq < SQ_NB; ++sq) total += threat_attacks_empty_board(cls, BLACK, sq, buf);
        attacks_per_color[cls] = total;
    }
    // ThreatProfile Full: 全 324 組を (攻め側, 攻め駒, 受け側, 受け駒) の順に積む
    u32 cum = 0;
    for (int as = 0; as < 2; ++as)
        for (int ac = 0; ac < kNumClasses; ++ac)
            for (int ds = 0; ds < 2; ++ds)
                for (int dc = 0; dc < kNumClasses; ++dc) {
                    pair_base[as * 162 + ac * 18 + ds * 9 + dc] = cum;
                    if (!excluded(as, ac, ds, dc)) cum += attacks_per_color[ac];
                }
    // from_offset / attack_order
    for (int p = 0; p < kNumPatterns; ++p)
        for (int a = 0; a < SQ_NB; ++a) {
            from_offset[p][a] = 0;
            for (int b = 0; b < SQ_NB; ++b) attack_order[p][a][b] = 255;
        }
    for (int cls = 0; cls < kNumClasses; ++cls) {
        for (int w = 0; w < 2; ++w) {
            if (w == 1 && !is_directional(cls)) continue;
            const int pattern = w == 0 ? cls : kNumClasses + cls;
            const Color c = w == 0 ? BLACK : WHITE;
            u32 off = 0;
            for (int sq = 0; sq < SQ_NB; ++sq) {
                from_offset[pattern][sq] = off;
                const int n = threat_attacks_empty_board(cls, c, sq, buf);
                for (int i = 0; i < n; ++i) attack_order[pattern][sq][buf[i]] = u8(i);
                off += n;
            }
        }
    }
    assert(cum == kBaseDimensions);
    (void)cum;
}

inline ThreatHm2::FastTables::FastTables() {
    const auto& T = tables();
    for (const Color p : COLOR) {
        for (int a = 0; a < 32; ++a) {
            pat[p][a] = 0;
            for (int b = 0; b < 32; ++b) base[p][a][b] = 0;
        }
        for (int a = 1; a < 32; ++a) {
            const Piece apc = Piece(a);
            const int ac = kClassOf[type_of(apc)];
            if (ac < 0) continue;
            const Color acol = color_of(apc);
            const Color oriented = p == BLACK ? acol : ~acol;
            pat[p][a] = u8((oriented == WHITE && is_directional(ac)) ? kNumClasses + ac : ac);
            for (int b = 1; b < 32; ++b) {
                const Piece tpc = Piece(b);
                const int dc = kClassOf[type_of(tpc)];
                if (dc < 0) continue;
                const int as = acol == p ? 0 : 1;
                const int ds = color_of(tpc) == p ? 0 : 1;
                base[p][a][b] = T.pair_base[as * 162 + ac * 18 + ds * 9 + dc];
            }
        }
        for (int m = 0; m < 2; ++m)
            for (int s = 0; s < SQ_NB; ++s) {
                Square fn = p == BLACK ? Square(s) : Inv(Square(s));
                if (m) fn = Mir(fn);
                sq[p][m][s] = u8(fn);
            }
    }
}

}  // namespace Eval::NNUE::Features
}  // namespace YaneuraOu

#endif  // defined(EVAL_SFNN) && defined(NNUE_THREAT_FEATURES)
#endif  // CLASSIC_NNUE_FEATURES_THREAT_HM2_H_INCLUDED
