// SPDX-License-Identifier: GPL-3.0
#pragma once
#include "refine.h"

namespace YaneuraOu::Island {
// [CORALIA 追加 0.3.4] 王手を受けていない必至で、全合法手に有効な抵抗が
// 一つもないことを確認できた場合だけ投了する。通常探索の候補数・並び・
// 読み筋を証明に使わない。調べ切れなければ空を返して元の順位を保つ。
class Resistance {
    Budget& budget;
    int drawLimit;
    int distance=0;
    Path starts;
    struct Turn {
        Position& p;
        StateInfo state{};
        explicit Turn(Position& board):p(board) {p.do_null_move(state);}
        ~Turn() {p.undo_null_move();}
    };

    // [CORALIA 追加] 元の盤面で相手が指せると仮定し、初めて詰みが成立する
    // 手数の全初手を取る。実戦の着手・履歴にパスを加えない。無駄合も含む
    // 全合法応手を検証し、未検証の合駒を理由に投了することを防ぐ。
    List shortest(Position& p,int cap) {
        Path checks;
        for (Move m:MoveList<LEGAL_ALL>(p))
            if (p.gives_check(m)) checks.push_back(m);
        List found;
        for (int d=1; d<=cap; d+=2) {
            for (auto m:checks) {
                if (budget.stop()) return {};
                auto route=refine(p,m,d,budget,budget,false);
                if (budget.expired()) return {};
                if (route) found.push_back(std::move(route));
            }
            if (!found.empty() || checks.empty()) break;
        }
        return found;
    }

    // [CORALIA 追加] 同じ駒・同じ移動先で、成の全応手が王手駒を取って
    // 不成と同じ局面に合流する場合だけ、不成を独立した脅威に数えない。
    // 成のときだけ指せる応手がある場合や、利きの違いが残る場合は別の筋。
    static bool covered(const Link& plain,const List& all) {
        for (const auto& promoted:all) {
            Move m=promoted->line.front();
            if (!promotionPair(plain->line.front(),m)) continue;
            for (auto& answer:promoted->children) {
                Move a=answer->line.front();
                if (a.to_sq()!=m.to_sq() || !child(plain->children,a)) return false;
            }
            return true;
        }
        return false;
    }
    // 早詰が生じる手には抵抗の効果がない。同手数なら元の有効な初手が
    // 一つでも消えていれば抵抗とする。単に総数が同じでも入れ替わりを見落とさない。
    Link unchanged(Position& p) {
        if (budget.stop() || repeat(p) || p.game_ply()>drawLimit) return {};
        List routes=shortest(p,std::min(distance,drawLimit-p.game_ply()+1));
        if (routes.empty()) return {};
        if (int(routes.front()->line.size())==distance)
            for (Move m:starts) {
                auto r=child(routes,m);
                if (!r || covered(r,routes)) return {};
            }
        order(routes,true);
        return routes.front();
    }

    // [CORALIA 追加] 王手をした場合は、攻め方が王手を解いたあと、元の脅威が
    // 残り、さらに玉方が何を指しても抵抗できない応手が一つあればよい。
    // 逆王手だけの応答や循環・打ち切りを、無抵抗の証明に代用しない。
    Link answerCheck(Position& p,int remaining) {
        if (remaining<2 || repeat(p) || p.game_ply()>drawLimit) return {};
        for (Move reply:MoveList<LEGAL_ALL>(p)) {
            if (budget.stop()) return {};
            if (p.gives_check(reply)) continue;
            List lines;
            {
                Step take(p,reply);
                if (repeat(p) || p.game_ply()>drawLimit) continue;
                {
                    Turn threat(p);
                    if (!unchanged(p)) continue;
                }
                if (!allDefenses(p,remaining-1,lines)) continue;
            }
            return compose(p,reply,std::move(lines),true);
        }
        return {};
    }

    bool allDefenses(Position& p,int remaining,List& lines) {
        if (remaining<2 || budget.stop() || repeat(p) || p.game_ply()>drawLimit
            || p.DeclarationWin()!=Move::none()) return false;
        Path quiet,checks;
        for (Move m:MoveList<LEGAL_ALL>(p))
            (p.gives_check(m)?checks:quiet).push_back(m);
        for (const Path* moves:{&quiet,&checks}) for (Move m:*moves) {
            if (budget.stop()) return false;
            Link route;
            {
                Step play(p,m);
                if (repeat(p)) return false;
                route=p.in_check()?answerCheck(p,remaining-1):unchanged(p);
            }
            if (!route || int(route->line.size())>=remaining) return false;
            lines.push_back(compose(p,m,{std::move(route)},false));
        }
        return !lines.empty() && !budget.expired();
    }

  public:
    Resistance(Budget& b,int limit):budget(b),drawLimit(limit){}
    List prove(Position& p,int cap) {
        if (cap<2 || p.in_check() || repeat(p) || budget.stop()) return {};
        {
            Turn threat(p);
            List refs=shortest(p,cap-1);
            if (refs.empty()) return {};
            distance=int(refs.front()->line.size());
            for (auto& r:refs) if (!covered(r,refs)) starts.push_back(r->line.front());
        }
        List all;
        if (starts.empty() || !allDefenses(p,cap,all)) return {};

        // [CORALIA 追加] 王手だけの引き延ばしを除外。早詰を招く手は次点。
        // 同手数なら駒収支、双方の持駒の使用などを玉方の共通基準で比較。
        // 最後に着手先１一～９九、移動元、符号で探索順への依存を除く。
        List shown;
        for (auto& r:all) {
            auto m=r->line.front();
            if (p.gives_check(m)) continue;
            if (std::any_of(all.begin(),all.end(),[&](const Link& other){
                return sameContinuation(r->line,other->line);
            })) continue;
            shown.push_back(r);
        }
        // [CORALIA 変更 0.3.5] 第２候補以降も通常の玉方と同じ比較を用いる。
        order(shown,false);
        if (budget.expired()) return {};
        return shown;
    }
};
} // namespace YaneuraOu::Island
