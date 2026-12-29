// SPDX-License-Identifier: GPL-3.0
// 2026-12-25 ShogiIsland. Local comparisons on fully specified continuations.
#pragma once
#include "../position.h"
#include "quota.h"
#include "../movegen.h"
#include <atomic>
#include <tuple>
#include <vector>
#include <chrono>
namespace YaneuraOu::Island {
using Path = std::vector<Move>;
// [CORALIA 追加] 候補手を比較する間だけ NAGISA の局面を進め、スコープを抜けた時に元の局面へ戻す。
struct Step {
    Position& p;
    Move m;
    StateInfo st{};
    Step(Position& pos,Move play) : p(pos),m(play) { p.do_move(m,st); }
    ~Step() { p.undo_move(m); }
    Step(const Step&)=delete;
};
struct Budget {
    using Clock=std::chrono::steady_clock;
    const std::atomic<bool>* cancel=nullptr;
    u64 left=6000000;
    Clock::time_point until=Clock::time_point::max();
    bool denied=false;
    bool expired() const {
        return denied || !left || (cancel && cancel->load(std::memory_order_relaxed))
               || (until!=Clock::time_point::max() && Clock::now()>=until);
    }
    bool stop() {
        if (expired()) return true;
        // CORALIA 試験。コピーした局所枠も１ノードずつ共通枠に計上する。
        if (!chargeAux()) { denied=true; return true; }
        --left;
        return false;
    }
};
// [CORALIA 追加] 盤面・手番・持ち駒が一致する 4 回目を履歴から調べ、連続王手をした側の負けと通常の千日手を区別する。
inline RepetitionState history(const Position& p) {
    auto base=p.state();
    if (!base || base->pliesFromNull<12) return REPETITION_NONE;
    auto at=base;
    unsigned matches=1;
    for (int d=2;d<=base->pliesFromNull;d+=2) {
        if (!at->previous || !at->previous->previous) break;
        at=at->previous->previous;
        if (base->board_key!=at->board_key || base->hand!=at->hand || ++matches!=4) continue;
        if (base->continuousCheck[p.side_to_move()]>=d) return REPETITION_LOSE;
        if (base->continuousCheck[~p.side_to_move()]>=d) return REPETITION_WIN;
        return REPETITION_DRAW;
    }
    return REPETITION_NONE;
}
inline bool repeat(const Position& p) { return history(p)!=REPETITION_NONE; }
// [CORALIA 追加] 王手を指した後は相手の手番。そこで相手の勝ちとなる連続王手の千日手を候補から除く。
inline bool forbidden(Position& p,Move m) {
    if (!m.is_ok() || p.state()->continuousCheck[p.side_to_move()]<10 || !p.gives_check(m)) return false;
    Step after(p,m);
    return history(p)==REPETITION_WIN;
}
// [CORALIA 追加] 同手数の読み筋は駒の損得と持ち駒の使い方で比較する。NAGISA の NNUE 評価値は変更しない。
// Scores are for a lexicographic comparison and never enter NAGISA's NNUE.
struct Merit {
    // [CORALIA 追加] ../evaluate.h の生駒の点数を用いる。成駒は取れば生駒に戻るため、駒得も生駒で数える。
    static int worth(PieceType pt) {
        constexpr int cost[]={0,90,315,405,495,855,990,540};
        return cost[int(pt)&7];
    }
    // balance = pieces captured by the attacker minus pieces captured by
    // the defender. A drop transfers a piece from hand to board. It only
    // becomes a material loss when the other side actually takes it.
    int balance=0, start=0, units=0, investment=0, taken=0;
    // [CORALIA 追加 0.3.5] 持ち駒を打つだけでは駒損にならない。
    // 受け方が初手と手順全体で使った持ち駒を駒収支から独立させて比較する。
    int ownStart=0, ownInvestment=0, ownUnits=0;
    int destination=81, origin=81, code=0;
    int loss() const { return balance; }
    Merit()=default;
    Merit(Position& p,const Path& moves,bool attacking) {
        std::vector<StateInfo> states(moves.size());
        unsigned i=0;
        for (Move m:moves) {
            const auto to=m.to_sq();
            if (!i) {
                destination=int(to);
                origin=m.is_drop()?81:int(m.from_sq());
                code=int(m.to_u16());
            }
            int value=worth(raw_type_of(p.piece_on(to)));
            if (attacking) {
                balance+=value;
                if (m.is_drop()) {
                    ++units;
                    investment+=worth(m.move_dropped_piece());
                    if (!i) start=investment;
                }
            } else {
                balance-=value;
                taken+=value;
                if (m.is_drop()) {
                    ++ownUnits;
                    ownInvestment+=worth(m.move_dropped_piece());
                    if (!i) ownStart=ownInvestment;
                }
            }
            attacking=!attacking;
            p.do_move(m,states[i++]);
        }
        while (i) p.undo_move(moves[--i]);
    }
    int net() const { return balance; }
    // [CORALIA 追加] 攻めは駒得の大きい順。次に盤上の手、安い駒打ち、打った枚数の少なさ、打った駒の合計点の低さを優先する。
    static bool attack(const Merit& x,const Merit& y) {
        // At equal distance: net captures, board move (start == 0),
        // cheaper initial drop, fewer drops, lower total hand commitment.
        return std::make_tuple(-x.net(),x.start,x.units,x.investment)
              <std::make_tuple(-y.net(),y.start,y.units,y.investment);
    }
    // [CORALIA 追加] 受けは攻め方の駒得が小さい順。同点なら攻め方が打つ駒の合計点、枚数、受け方が取った駒の合計点が大きい順。
    static bool defense(const Merit& x,const Merit& y) {
        // [CORALIA 追加 0.3.5] 既存条件の同点時だけ、盤上・安い持駒・
        // 使用総額・枚数の順に比較。最後は１一～９九、移動元、符号で確定する。
        auto key=[](const Merit& a) {
            return std::make_tuple(a.loss(),-a.investment,-a.units,-a.taken,
                     a.ownStart,a.ownInvestment,a.ownUnits,a.destination,a.origin,a.code);
        };
        return key(x)<key(y);
    }
};
}
