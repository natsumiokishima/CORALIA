// SPDX-License-Identifier: GPL-3.0
#pragma once
#include "policy.h"
#include "resistance.h"

namespace YaneuraOu::Island {
// [CORALIA 追加 0.3.5] 通常探索の mate に対する読み筋の選び直し。
// 一つの go の主スレッドだけで使う。着手列が異なれば合流局面でも別に扱う。
// NAGISA の探索窓、置換表、評価値と初手、専用探索の証明木には書き戻さない。
class Continuations {
    using Prefix=std::vector<u16>;
    struct Node {
        std::map<u16,Choice> seen;
        Decision::List shortLosses;
        bool checkedQuiet=false, allQuick=false, audit=false, resign=false;
        int checkedDepth=0;
        u64 effort=0;
        Link proof;
    };
    std::map<Prefix,Node> nodes;
    struct Saved { Path original, shown; Value value; };
    std::map<u16,Saved> cache;

    // 応手のあとも同じ手順が成立するという仮定を置かない。
    // 比較対象はこの着手列から指し直せる、終局までそろった通常探索の手順。
    static bool complete(Position& p,const Choice& c,int limit) {
        if (c.pv.empty() || int(c.pv.size())!=VALUE_MATE-std::abs(int(c.value))
             || int(c.pv.size())>limit) return false;
        std::vector<StateInfo> st(c.pv.size());
        size_t n=0;
        for (Move m:c.pv) {
            if (!legal(p,m)) break;
            p.do_move(m,st[n++]);
            if (repeat(p)) break;
        }
        bool ok=n==c.pv.size() && !repeat(p) && p.in_check() && !MoveList<LEGAL_ALL>(p).size();
        while(n) p.undo_move(c.pv[--n]);
        return ok;
    }
    // [CORALIA 追加 0.3.5] 王手をかけずに受けた場合の全合法手を調べる。
    // １手詰の初手数と最善の詰め方が判明した手だけを加える。
    // １手詰を回避した手は別途、通常探索で読んだ手順に従って比較する。
    static void direct(Position& p,Node& node,Budget& b) {
        if (node.checkedQuiet || b.expired()) return;
        Decision::List result;
        bool all=true;
        for (Move m:MoveList<LEGAL_ALL>(p)) {
            if (p.gives_check(m)) continue;
            if (b.stop()) return;
            Choice c;
            c.pv={m};
            c.value=mated_in(2);
            {
                Step defend(p,m);
                if (repeat(p) || !Decision::mateNext(p,c)) { all=false; continue; }
            }
            c.cost=Merit(p,c.pv,false);
            c.actual=c.starts;
            c.adjusted=c.effect=2;
            result.emplace_back(std::move(c));
        }
        if (b.expired()) return;
        node.shortLosses.swap(result);
        node.allQuick=all && !node.shortLosses.empty();
        node.checkedQuiet=true;
    }

    // 攻めは同じ最短手数の全王手を比べ、受けはその全応手を比較する。
    // 比較が中断された深さは確定させず、探索が進んだ段階で再試行する。
    static Link solve(Position& p,Node& node,int cap,Budget& b,Budget& blocks,bool filter) {
        if (node.proof || cap<=node.checkedDepth || b.expired()) return node.proof;
        for (int d=node.checkedDepth ? node.checkedDepth+2 : 1;d<=cap;d+=2) {
            if (node.effort && b.left<=node.effort) break;
            auto before=b.left;
            auto result=Refinement::Search(b,blocks,filter).bestAttack(p,d);
            if (b.expired()) {node.effort=before;break;}
            node.effort=0;
            node.checkedDepth=d;
            if (result) {node.proof=result;break;}
        }
        return node.proof;
    }

  public:
    // [CORALIA 追加 0.3.5] 探索窓の内側で返った、直前の表示候補に続く別の手。
    // 非PV・除外探索・別の手順の値を候補へ混ぜない。
    template<typename Stack>
    void observe(Stack* ss,Move m,Value local,const Search::PVMoves& tail,int depth) {
        int ply=ss->ply;
        if (ply<1 || ply>=MAX_PLY || !is_mate_or_mated(local)) return;
        const auto first=ss-ply;
        bool follows=false;
        for (const auto& row:current.rows) {
            if (int(row.pv.size())<ply || !is_mate_or_mated(row.value)) continue;
            int i=0;
            while (i<ply && first[i].currentMove==row.pv[i] && first[i].excludedMove==Move::none()) ++i;
            if (i==ply) {follows=true;break;}
        }
        if (!follows) return;
        Choice c;
        c.pv.push_back(m);
        for (Move x:tail) {
            if (!x.is_ok()) break;
            c.pv.push_back(x);
        }
        if (int(c.pv.size())!=VALUE_MATE-std::abs(int(local))) return;
        c.value=local;
        c.depth=depth;
        Prefix prefix;
        for (int i=0;i<ply;++i) prefix.push_back(first[i].currentMove.to_u16());
        auto& old=nodes[prefix].seen[m.to_u16()];
        if (depth>=old.depth) old=std::move(c);
    }

    // [CORALIA 変更] 受けた直後の局面について、全応手を検査し終えた証明だけを返す。
    // 短い PV や途中で打ち切られた参考手順を手数の根拠には使わない。
    Link replyProof(Move defense) const {
        auto it=nodes.find(Prefix{defense.to_u16()});
        return it==nodes.end() ? Link{} : it->second.proof;
    }

    Path select(Position& p,const Choice& row,int maximum,int drawLimit,
                Budget& b,Budget& blocks,bool filter,bool quick=false) {
        if (!is_mate_or_mated(row.value) || row.pv.empty()) return row.pv;
        const auto key=row.pv.front().to_u16();
        const auto old=cache.find(key);
        auto fallback=[&](){
            return old!=cache.end() && old->second.value==row.value && old->second.original==row.pv
                   ? old->second.shown : row.pv;
        };
        if (b.expired() || (quick && old!=cache.end() && old->second.value==row.value
                              && old->second.original==row.pv)) return fallback();
        Path line=row.pv;
        Prefix prefix;
        int distance=VALUE_MATE-std::abs(int(row.value));
        const int cap=std::min({maximum,int(MAX_PLY)-1,drawLimit-p.game_ply()+1});
        if (distance<2 || cap<2 || distance>cap) return line;
        std::vector<StateInfo> states(cap);
        int n=0;
        bool aborted=false;
        while (n<int(line.size()) && n<cap) {
            Move m=line[n];
            if (!legal(p,m)) {line.resize(n);break;}
            p.do_move(m,states[n++]);
            prefix.push_back(m.to_u16());
            if (n>=distance || n>=cap || repeat(p) || p.DeclarationWin()!=Move::none()) {
                line.resize(n);
                break;
            }
            if (b.stop()) {aborted=true;break;}
            auto& node=nodes[prefix];
            bool win=(n%2==0)==(row.value>0);
            int remain=distance-n;
            Path tail(line.begin()+n,line.end());
            if (win) {
                // 非王手の必至も、その途中で詰みが確認できれば証明済みの続きに替える。
                bool check=!tail.empty() && legal(p,tail.front()) && p.gives_check(tail.front());
                // １つの途中局面の短縮で後続局面の比較を打ち切らない。
                // 残りの手数に応じて予算を配り、探索が進めば配分も増える。
                Budget portion=b;
                const auto share=portion.left=std::max<u64>(1,b.left/remain);
                auto witness=solve(p,node,check && !quick ? remain : 1,portion,blocks,filter);
                b.left-=std::min<u64>(b.left,share-portion.left);
                if (witness && int(witness->line.size())<=remain) {
                    line.resize(n);
                    line.insert(line.end(),witness->line.begin(),witness->line.end());
                    break;
                }
            } else if (!p.in_check() && remain>=2) {
                direct(p,node,b);
                if (!quick && node.allQuick && !node.audit && !b.expired()) {
                    // 投了は初手と同様に全合法手を調べて確認。途中に resign は挿入しない。
                    auto alternatives=Resistance(b,drawLimit).prove(p,cap-n);
                    node.audit=!b.expired();
                    node.resign=node.audit && !alternatives.empty();
                }
                if (node.resign) {line.resize(n);break;}
            }
            if (b.expired()) {aborted=true;break;}
            Decision choices;
            // 非王手の受けに未確認の筋があり元の手順がここで途切れた場合、
            // 早詰となる候補だけで残りを埋めない。
            if (!win && !p.in_check() && (node.allQuick || !tail.empty()))
                choices.candidates=node.shortLosses;
            auto add=[&](Choice c,bool primary) {
                if (c.pv.empty() || (c.value>0)!=win || !legal(p,c.pv[0])) return;
                if (std::any_of(choices.candidates.begin(),choices.candidates.end(),
                    [&](const Choice& v){return v.pv.front()==c.pv.front();})) return;
                if (!primary && !complete(p,c,cap-n)) return;
                if (primary) {
                    // 途中までの元の読み筋も、分岐後の盤面で全手の合法性を照合。
                    std::vector<StateInfo> st(c.pv.size());
                    size_t k=0;
                    for (Move x:c.pv) {
                        if (!legal(p,x)) break;
                        p.do_move(x,st[k++]);
                        if (repeat(p)) break;
                    }
                    c.pv.resize(k);
                    while(k) p.undo_move(c.pv[--k]);
                }
                choices.add(p,std::move(c),win);
            };
            Choice initial;
            initial.pv=tail;
            initial.value=win?mate_in(remain):mated_in(remain);
            // [CORALIA 追加 0.3.5] 同値で先頭から全手一致する場合だけ、
            // 既に読み切った長い方を採用する。異なる変化との接ぎ合わせはしない。
            if (!tail.empty() && int(tail.size())<remain) {
                auto hit=node.seen.find(tail.front().to_u16());
                if (hit!=node.seen.end() && hit->second.value==initial.value
                    && hit->second.pv.size()>tail.size()
                    && std::equal(tail.begin(),tail.end(),hit->second.pv.begin())
                    && complete(p,hit->second,cap-n))
                    initial=hit->second;
            }
            add(initial,true);
            for (auto& pair:node.seen) add(pair.second,false);
            if (choices.candidates.empty()) break;
            if (b.expired()) {aborted=true;break;}
            choices.rank(p,win,p.in_check());
            auto& best=choices.candidates.front();
            if (best.pv!=tail) {
                line.resize(n);
                line.insert(line.end(),best.pv.begin(),best.pv.end());
                distance=n+VALUE_MATE-std::abs(int(best.value));
            }
        }
        while(n) p.undo_move(line[--n]);
        if (aborted || line.empty()) return fallback();
        cache[key]={row.pv,line,row.value};
        return line;
    }
};
} // namespace YaneuraOu::Island
