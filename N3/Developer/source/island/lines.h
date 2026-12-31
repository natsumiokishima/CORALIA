// SPDX-License-Identifier: GPL-3.0
// ShogiIsland, 2026-12-25. Each result owns its response tree and PV.
#pragma once
#include "blocks.h"
#include "../mate/mate.h"
#include <memory>
#include <algorithm>
namespace YaneuraOu::Island {
// [CORALIA 追加] 詰み探索が返した手を NAGISA の局面上で復元し、駒情報と合法性を検査する。
inline bool legal(Position& p,Move m) {
    return m.is_ok() && p.to_move(Move16(m.to_u16()))==m &&
        p.pseudo_legal_s<true>(m) && p.legal(m);
}
template<class PV> inline std::string notation(const PV& pv) {
    std::string result;
    for (auto m:pv) {
        if (!result.empty()) result+=' ';
        result+=USIEngine::move(m);
    }
    return result;
}
// [CORALIA 追加] 初手の成・不成だけが異なり、以後の全手が一致する場合に表示を成の一行にまとめる。
// この比較で局面や証明木を同一視すると、成・不成で異なる利きを見落とす。
// Compare the complete USI continuation. A Move also caches piece data in
// its upper bits, which can differ after promotion even for the same move.
// Never identify positions or proof subtrees by this display equivalence.
inline bool promotionPair(Move plain, Move promoted) {
    return !plain.is_drop() && !plain.is_promote() &&
           (plain.to_u16() ^ promoted.to_u16()) == MOVE_PROMOTE;
}
inline bool sameContinuation(const Path& plain, const Path& promoted) {
    return !plain.empty() && plain.size()==promoted.size()
        && promotionPair(plain.front(),promoted.front())
        && std::equal(plain.begin()+1,plain.end(),promoted.begin()+1,
                      [](Move a,Move b){return a.to_u16()==b.to_u16();});
}
struct Route;
using Link=std::shared_ptr<Route>;
using List=std::vector<Link>;
struct Route {
    Path line;
    List children;
    Merit cost;
};
inline Link child(const List& list,Move m) {
    for (const auto& x:list) if (x->line.front()==m) return x;
    return {};
}
// [CORALIA 追加] 攻めは短手数、受けは長手数を優先する。同手数の比較は economy.h の Merit に委ねる。
inline void order(List& list,bool attack) {
    std::stable_sort(list.begin(),list.end(),[&](const Link& l,const Link& r){
        if (l->line.size()!=r->line.size())
            return attack ? l->line.size()<r->line.size() : l->line.size()>r->line.size();
        return attack ? Merit::attack(l->cost,r->cost) : Merit::defense(l->cost,r->cost);
    });
}
// [CORALIA 追加] 次の手番の第 1 候補から表示用の読み筋を組み立てる。他の応手も children に保存する。
inline Link compose(Position& p,Move first,List replies,bool attack) {
    auto result=std::make_shared<Route>();
    order(replies,!attack);
    auto& pv=result->line;
    pv.push_back(first);
    if (!replies.empty()) {
        auto& tail=replies.front()->line;
        pv.insert(pv.end(),tail.begin(),tail.end());
    }
    result->children=std::move(replies);
    result->cost=Merit(p,pv,attack);
    return result;
}
inline bool isBlock(const Position& p,Move m) {
    return p.in_check() && (m.is_drop() ||
        (p.empty(m.to_sq()) && type_of(p.moved_piece_before(m))!=KING));
}
inline bool has(const Path& list,Move m) {
    return std::find(list.begin(),list.end(),m)!=list.end();
}
// [CORALIA 追加] 詰みの証明木を再生し、攻め方の各手が王手であり、全合法応手を読み切っていることを確認する。
// 無駄合を表示上省く場合も、その応手の検証を先に済ませる。
// Validate the entire certificate, not only the principal variation.
struct Certificate {
    std::atomic<bool>& cancel;
    Budget blocks;
    bool filter;
    using Node=std::shared_ptr<Mate::Dfpn::Solution>;
    Link read(Position& p,const Node& node,bool attacker=true) {
        if (cancel || !node) return {};
        auto m=p.to_move(Move16(node->move.to_u16()));
        if (!legal(p,m) || (attacker && !p.gives_check(m))) return {};
        List answers;
        {
            Step played(p,m);
            if (repeat(p)) return {};
            if (!attacker) {
                if (node->children.size()!=1) return {};
                auto next=read(p,node->children.front(),true);
                if (!next) return {};
                answers.push_back(next);
            } else {
                bool interposes=false;
                Path legalMoves;
                for (Move a:MoveList<LEGAL_ALL>(p)) {
                    legalMoves.push_back(a);
                    interposes|=isBlock(p,a);
                }
                Path hidden;
                for (Move a:legalMoves) {
                    auto it=std::find_if(node->children.begin(),node->children.end(),
                        [a](const Node& n){ return n->move.to_u16()==a.to_u16(); });
                    if (it==node->children.end()) return {};
                    auto next=read(p,*it,false);
                    if (!next) return {};
                    answers.push_back(next);
                }
                // Only a leading interposition can lengthen this continuation.
                // Recheck all blocks when the position itself becomes the root.
                if (interposes && filter && !blocks.expired()) {
                    order(answers,false);
                    if (isBlock(p,answers.front()->line.front())) {
                        hidden=uselessAfterMate(p,blocks);
                        answers.erase(std::remove_if(answers.begin(),answers.end(),
                            [&](const Link& r){return has(hidden,r->line.front());}),answers.end());
                    }
                }
            }
        }
        return compose(p,m,std::move(answers),attacker);
    }
};
// [CORALIA 追加] 前回の証明を別の局面で使わないように、手数・局面履歴・無駄合設定・探索手数・引き分け手数を照合する。
struct Record {
    int ply;
    // [CORALIA 変更] NAGISA の 128 bit キーを上下とも照合する。
    std::vector<Key> keys;
    bool filter;
    int distance, drawLimit;
    Record(const Position& p,bool f,int d,int lim):ply(p.game_ply()),filter(f),distance(d),drawLimit(lim) {
        auto at=p.state();
        for (int i=0;at && i<=p.state()->pliesFromNull;++i,at=at->previous)
            keys.push_back(at->key());
    }
    bool operator==(const Record& r) const {
        return ply==r.ply && filter==r.filter && distance==r.distance &&
               drawLimit==r.drawLimit && keys==r.keys;
    }
};
struct Saved {
    Record record;
    List list;
    bool attack;
};
using Archive=std::vector<Saved>;
} // namespace
