// SPDX-License-Identifier: GPL-3.0
#pragma once
#include "continuation.h"

namespace YaneuraOu::Island {
// [CORALIA 1.0α6] 必至の受けの直後から詰む手数の上限を、同じ go 内で初手別に保存。
// 読み筋の途中で短縮が見つかっても、それだけでは他の応手を含む証明にならない。
// 読み筋は王手を試す順序にだけ用い、脇の応手にも一つずつ証明を要求する。
class DefenseReview {
    std::map<u16,Link> known;
    std::map<u16,Path> attempted;
    Path guide;
    static Link verify(Position& p,const Path& path,size_t i,Budget& b,bool filter) {
        if (i>=path.size() || b.stop() || repeat(p) || p.DeclarationWin()!=Move::none()) return {};
        Move m=p.to_move(Move16(path[i].to_u16()));
        if (!legal(p,m) || !p.gives_check(m)) return {};
        List replies;
        {
            Step check(p,m);
            if (repeat(p)) return {};
            Path legalReplies,hidden;
            bool blocks=false;
            const MoveList<LEGAL_ALL> all(p);
            for (Move a:all) {
                legalReplies.push_back(a);
                blocks|=isBlock(p,a);
            }
            if (filter && blocks && Interposition::Proof(b,nullptr,0,0,true).terminal(p,all))
                hidden=legalReplies;
            for (Move a:legalReplies) {
                if (has(hidden,a)) continue;
                if (i+2>=path.size() || b.stop()) return {};
                // [CORALIA 1.0β2] 合駒を取る王手を、短縮手順の検証にも含める。
                const Square block=filter && isBlock(p,a) ? a.to_sq() : SQ_NONE;
                Link next;
                {
                    Step reply(p,a);
                    if (a.to_u16()==path[i+1].to_u16())
                        next=verify(p,path,i+2,b,filter);
                    else {
                        // 合駒の判定を含め、通常の詰み短縮と同じ時間・ノード制限を共有。
                        Refinement::Search other(b,b,filter);
                        next=other.bestAttack(p,int(path.size()-i-2),block,int(i)+2);
                    }
                }
                if (!next || b.expired()) return {};
                replies.push_back(compose(p,a,{std::move(next)},false));
            }
            if (filter && blocks && hidden.empty() && !b.expired()) {
                hidden=Interposition::Proof(b,nullptr,0,0,true).findAfterMate(p);
                replies.erase(std::remove_if(replies.begin(),replies.end(),[&](const Link& r){
                    return has(hidden,r->line.front());
                }),replies.end());
            }
            for (const auto& r:replies)
                if (r->line.size() >= path.size()-i) return {};
        }
        if (b.expired()) return {};
        return compose(p,m,std::move(replies),true);
    }
    void keep(Move first,const Link& proof,bool diagnose) {
        if (!proof) return;
        auto& best=known[first.to_u16()];
        if (best && best->line.size()<=proof->line.size()) return;
        best=proof;
        if (guide.empty() || best->line.size()<guide.size()) guide=best->line;
        if (diagnose)
            sync_cout << "info string CORALIA verified defense " << USIEngine::move(first)
                      << " remaining " << best->line.size() << " line " << notation(best->line) << sync_endl;
    }
    void probe(Position& p,Move m,const Path& path,Budget& b,bool filter,bool diagnose) {
        if (b.expired() || path.empty() || !(path.size()%2) || !legal(p,m)) return;
        auto& old=attempted[m.to_u16()];
        if (old==path) return;
        Step defense(p,m);
        auto proof=verify(p,path,0,b,filter);
        if (!b.expired()) old=path;
        keep(m,proof,diagnose);
    }
  public:
    Path hidden;
    void observe(Position& p,const Choice& x,const Path& line,const Link& proof,
                 int cap,Budget& b,bool filter,bool diagnose) {
        const int n=VALUE_MATE+x.value;
        if (!is_mated(x.value) || n>cap || n<=2) return;
        Move m=x.pv.front();
        if (proof && int(proof->line.size())+1<n) keep(m,proof,diagnose);
        if (line.size()>1 && int(line.size())<n && line.front()==m)
            probe(p,m,Path(line.begin()+1,line.end()),b,filter,diagnose);
    }
    // 同じ筋が他の候補にも通じるかを各局面で検証。表示件数による足切りは順位決定後。
    void apply(Position& p,Decision& view,const Decision& raw,int cap,Budget& b,bool filter,bool diagnose) {
        if (known.empty()) return;
        const auto base=view.candidates;
        Decision next;
        bool changed=false;
        auto evaluate=[&](const Choice& x) {
            const Move m=x.pv.front();
            const int n=VALUE_MATE+x.value;
            auto hit=known.find(m.to_u16());
            if (n<=cap && !guide.empty() && int(guide.size())+1<n
                && (hit==known.end() || hit->second->line.size()>guide.size())) {
                const auto trial=guide;
                probe(p,m,trial,b,filter,diagnose);
                hit=known.find(m.to_u16());
            }
            if (hit!=known.end() && int(hit->second->line.size())+1<n) {
                Choice y;
                y.pv={m};
                const auto& tail=hit->second->line;
                y.pv.insert(y.pv.end(),tail.begin(),tail.end());
                y.value=mated_in(int(y.pv.size()));
                y.depth=x.depth;
                next.add(p,std::move(y),false);
                changed=true;
            } else if (!has(raw.omitted,m)) next.candidates.push_back(x);
            // 再比較前に省いた不成にも個別に短縮を検証する。確認できたときは
            // 更新後の成の手順と比較し、未確認の旧手順はここから復活させない。
        };
        for (const auto& x:base) if (is_mated(x.value)) evaluate(x);
        if (!changed) return;
        for (const auto& x:raw.candidates) {
            if (std::none_of(base.begin(),base.end(),[&](const Choice& y){return y.pv.front()==x.pv.front();}))
                evaluate(x);
        }
        next.rank(p,false,false);
        for (const auto& x:base) if (!is_mated(x.value)) next.candidates.push_back(x);
        view.candidates.swap(next.candidates);
    }
    // 成と不成の以後の全手が一致した場合だけ不成を除く。途切れたPVの一致は採用しない。
    static bool endsInMate(Position& p,const Path& pv) {
        std::vector<StateInfo> states(pv.size());
        size_t n=0;
        for (Move m:pv) {
            if (!legal(p,m)) break;
            p.do_move(m,states[n++]);
            if (repeat(p)) break;
        }
        const bool mate=n==pv.size() && !repeat(p) && p.in_check() && !MoveList<LEGAL_ALL>(p).size();
        while (n) p.undo_move(pv[--n]);
        return mate;
    }
    void deduplicate(Position& p,const Decision::List& list) {
        hidden.clear();
        for (const auto& x:list) {
            if (x.pv.front().is_promote() || x.pv.front().is_drop()
                || !is_mate_or_mated(x.value)) continue;
            for (const auto& y:list) if (is_mate_or_mated(y.value) && sameContinuation(x.pv,y.pv)
                && ((x.value==y.value && int(x.pv.size())==VALUE_MATE-std::abs(int(x.value)))
                    || (endsInMate(p,x.pv) && endsInMate(p,y.pv)))) {
                hidden.push_back(x.pv.front());
                break;
            }
        }
    }
};
} // namespace YaneuraOu::Island
