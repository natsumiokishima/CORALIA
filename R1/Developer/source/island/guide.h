// SPDX-License-Identifier: GPL-3.0
#pragma once
#include "lines.h"
#include <mutex>
#include <sstream>

namespace YaneuraOu::Island {

// [CORALIA 追加 0.3.5] 通常探索の読み筋は探索順のヒントに限る。証明木・
// 不詰を確認した深さとは別に保存し、これだけでは表示にも着手にも使わない。
struct Guide {
    Path pv;                   // いまの局面からの手順。玉方なら応手を先頭に含む。
    int length;                // 通常探索の予想手数。上限の証明ではない。
    bool attack;
};
struct SavedGuide {
    Record record;
    Guide hint;
};
// [CORALIA 1.0α9] Windows の LTO では、inline にすると初期化ルーチンをリンクできない。
// 使うソースは yaneuraou-search.cpp だけなので static で宣言する。
static thread_local std::vector<SavedGuide> nextGuides;

// 通常探索と専用探索は別の局面を所有。受け渡すのはコピーした符号と手数だけ。
class Guides {
    std::mutex guard;
    std::map<std::pair<bool,u16>,Guide> entries;
public:
    void remember(Guide g) {
        if (g.pv.empty()) return;
        const auto id=std::make_pair(g.attack,g.pv.front().to_u16());
        std::lock_guard<std::mutex> lock(guard);
        auto i=entries.find(id);
        if (i!=entries.end() && (i->second.length<g.length ||
            (i->second.length==g.length && i->second.pv.size()>=g.pv.size()))) return;
        entries[id]=std::move(g);
    }

    void learn(Position& p,Value value,const std::string& pv,int limit) {
        if (!is_mate_or_mated(value)) return;
        const int target=VALUE_MATE-std::abs(int(value));
        const bool attack=value>0;
        if (target<1 || target>limit || (target%2==1)!=attack || (!attack && !p.in_check())) return;
        // 非王手を含む通常探索の mate を、連続王手の手数として引き継がない。
        std::istringstream input(pv);
        std::string token;
        Path path;
        std::vector<StateInfo> st(target);
        bool ok=true;
        while (int(path.size())<target && input>>token) {
            auto s=USIEngine::to_move16(token);
            if (!s.is_ok()) { ok=false; break; }
            const Move m=p.to_move(s);
            if (!legal(p,m) || ((path.size()%2==0)==attack && !p.gives_check(m))) {
                ok=false;
                break;
            }
            p.do_move(m,st[path.size()]);
            path.push_back(m);
            if (repeat(p)) { ok=false; break; }
        }
        for (auto it=path.rbegin();it!=path.rend();++it) p.undo_move(*it);
        if (ok && path.size()>size_t(!attack)) remember({std::move(path),target,attack});
    }

    // 自身の読み筋を優先。同じ升への合駒を替えた場合も同じ王手を試す。
    // 駒種で異なる利き・持ち駒を含め、証明は切り分けて各局面で取り直す。
    Guide bestFor(Move evasion,int limit,const Path& allowed) {
        std::lock_guard<std::mutex> lock(guard);
        Guide best{{},limit+1,true};
        bool exact=false;
        for (auto& kv:entries) {
            const auto& h=kv.second;
            if (h.attack==evasion.is_ok() || h.length-int(!h.attack)>limit) continue;
            if (h.attack ? !has(allowed,h.pv.front()) : h.pv.front().to_sq()!=evasion.to_sq()) continue;
            bool match=h.attack || h.pv.front()==evasion;
            if (match<exact || (match==exact && h.length-int(!h.attack)>=best.length)) continue;
            exact=match;
            best=h;
            if (!h.attack) {
                best.pv.erase(best.pv.begin());
                --best.length;
            }
        }
        return best;
    }

    // join 後だけ呼ぶ。１手・２手進めたときも同じ対局・履歴・設定に限定する。
    void save(Position& p,bool filter,int maximum,int drawLimit) {
        for (const auto& kv:entries) {
            const auto& h=kv.second;
            StateInfo states[2]{};
            size_t n=0;
            while (n<2 && n+1<h.pv.size()) {
                p.do_move(h.pv[n],states[n]);
                ++n;
                const bool attack=(n%2==0)==h.attack;
                if (h.pv.size()-n>size_t(!attack))
                    nextGuides.push_back({Record(p,filter,maximum,drawLimit),
                        {Path(h.pv.begin()+n,h.pv.end()),h.length-int(n),attack}});
            }
            while (n) p.undo_move(h.pv[--n]);
        }
    }
};
} // namespace YaneuraOu::Island
