// SPDX-License-Identifier: GPL-3.0
// Improve an already proved attack. Every published route owns a witness
// for each effective reply. An interrupted comparison retains no partial tree.
#pragma once

#include "../usi.h"
#include "lines.h"
#include "settings.h"

namespace YaneuraOu::Island {
namespace Refinement {

// [CORALIA 追加] 発見済みの詰みについて、手数を短縮できるか、同手数で駒を効率よく使えるかを調べる。
// 比較が中断されたときは未完成の手順を返さず、呼び出し側で従来の証明を保持する。
class Search {
    Budget& work;
    Budget& interpositions;
    bool filter;
    bool perPosition;
    bool interrupted = false;
    bool incomplete = false;

    bool stopped() {
        if (!interrupted && work.stop()) interrupted = true;
        return interrupted;
    }

    // [CORALIA 追加] 攻め方の手数上限を 1、3、5 手と増やす。同じ上限で王手を一通り比べてから最良の手を選ぶ。
    // Complete a whole distance before comparing costs. Do this separately
    // for every reply: a shorter branch need not spend its sibling's budget
    // of plies, even if that sibling sets the displayed principal variation.
    // [CORALIA 1.0β2] 合駒を取る王手だけは、表示手数を超える最後の一巡でも
    // 読む。合駒とその取りを省けるかは、全応手の詰みを確認した後に決める。
    Link shortest(Position& p, int cap, Square block, int ply) {
        if (cap < 1 || ply >= MaxPly || stopped() || repeat(p)) return {};
        Path candidates;
        // [CORALIA 追加 0.3.5] 読み筋途中の逆王手では王手回避を兼ねる王手だけを読む。
        if (p.in_check()) {
            for (Move m : MoveList<LEGAL_ALL>(p))
                if (p.gives_check(m)) candidates.push_back(m);
        } else {
            for (Move m : MoveList<CHECKS_ALL>(p))
                if (p.legal(m)) candidates.push_back(m);
        }
        if (candidates.empty()) return {};
        const int limit = cap + (block == SQ_NONE ? 0 : 2);
        for (int n = 1; n <= limit; n += 2) {
            Link best;
            for (Move m : candidates) {
                if (n > cap && m.to_sq() != block) continue;
                Link trial = attack(p, m, n, ply);
                if (n > cap && trial) return trial;
                if (interrupted) return {};
                if (trial && (!best || trial->line.size() < best->line.size()
                    || (trial->line.size() == best->line.size()
                        && Merit::attack(trial->cost, best->cost))))
                    best = std::move(trial);
            }
            if (best) return best;
        }
        return {};
    }

    bool answer(Position& p, Move reply, int cap, List& replies, int ply, Square block=SQ_NONE) {
        if (cap < 3) return false;
        Link next;
        {
            Step evasion(p, reply);
            next = shortest(p, cap - 2, block, ply + 2);
        }
        if (!next) return false;
        replies.push_back(compose(p, reply, {std::move(next)}, false));
        return true;
    }

    // [CORALIA 1.0β2] 合駒以外の応手を先に読み切る。詰み上がりは N=0。
    Link attack(Position& p, Move check, int cap, int ply) {
        if (stopped()) return {};
        List replies;
        {
            Step giveCheck(p, check);
            if (repeat(p) || !p.in_check()) return {};
            Path blocks;
            // An ordinary flight or capture can refute the trial immediately.
            // Obtain a Kakinoki proof only if all these replies are covered.
            const MoveList<LEGAL_ALL> legalReplies(p);
            for (Move reply : legalReplies) {
                if (filter && isBlock(p, reply)) blocks.push_back(reply);
                else if (!answer(p, reply, cap, replies, ply)) return {};
            }
            if (!blocks.empty()) {
                const bool terminalOnly=replies.empty();
                if (!terminalOnly)
                    for (Move reply:blocks)
                        if (!answer(p,reply,cap,replies,ply,reply.to_sq())) return {};
                Budget local = interpositions;
                // [CORALIA 1.0α2] 詰み確定後の初手比較では局面ごとの無駄合判定と
                // 初手全体の検証上限をともに守る。先に読んだ別の合駒が１回分を
                // 使い切っても、未検証のまま全局面を同じ扱いにはしない。
                if (perPosition) local.left=std::min(local.left,work.left);
                const auto before=local.left;
                local.until = std::min(local.until, work.until);
                if (!local.cancel) local.cancel = work.cancel;
                Interposition::Proof classifier(local,nullptr,0,0,perPosition);
                Path hidden;
                if (replies.empty()) {
                    if (classifier.terminal(p,legalReplies)) hidden=blocks;
                } else {
                    hidden=classifier.findAfterMate(p);
                    replies.erase(std::remove_if(replies.begin(),replies.end(),[&](const Link& r){
                        return has(hidden,r->line.front());
                    }),replies.end());
                }
                if (perPosition) {
                    work.left-=before-local.left;
                    if (local.expired()) incomplete=true;
                } else interpositions.left = local.left;
                if (terminalOnly && hidden.empty())
                    for (Move reply:blocks)
                        if (!answer(p,reply,cap,replies,ply)) return {};
                // 未確認の合駒も含め、残った応手はすべて手数内に収める。
                for (const auto& r:replies)
                    if (int(r->line.size()) >= cap) return {};
            }
        }
        return compose(p, check, std::move(replies), true);
    }

  public:
    Search(Budget& search, Budget& blocks, bool remove, bool compare = false)
        : work(search), interpositions(blocks), filter(remove), perPosition(compare) {}

    bool complete() const {return !interrupted && !incomplete;}

    Link bestAttack(Position& p,int maximum,Square block=SQ_NONE,int ply=0) {
        return shortest(p,std::min(maximum,int(MAX_PLY)-1),block,ply);
    }

    // [CORALIA 追加] 初手を固定する場合も、受け方の応手ごとにその先の最短手順を調べる。
    Link solve(Position& p, Move required, int maximum) {
        if (maximum < 1 || !legal(p, required) || !p.gives_check(required)
            || repeat(p)) return {};
        // The root move is fixed. Its longest effective defense determines
        // distance; no iterative re-search of this entire root is needed.
        return attack(p, required, std::min(maximum, int(MAX_PLY) - 1), 0);
    }
};
} // namespace Refinement

inline Link refine(Position& p, Move required, int maximum, Budget& search,
                   Budget& blocks, bool filter) {
    return Refinement::Search(search, blocks, filter).solve(p, required, maximum);
}
} // namespace YaneuraOu::Island
