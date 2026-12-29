// SPDX-License-Identifier: GPL-3.0
// CORALIA 0.3.1. Normal-search ordering, after ARELIA 0.1.3.
// This is a view of completed NAGISA PVs. It neither changes the searcher's
// RootMoves order nor asserts that a replay has proved a forced mate.
#pragma once
#include "economy.h"
#include <algorithm>
#include <climits>
#include <map>
#include <vector>

namespace YaneuraOu::Island {

// [CORALIA 追加] NAGISA の通常探索で観測した相手の最短の寄せに結びつく初手を集計する。
// 探索されなかった筋も含む全数とは限らない。quiet はこのうち王手以外の初手数。
// Measured in the ordinary reply loop, before converting scores for USI.
// Only the shortest distance observed so far contributes mating starts.
struct Starts {
    Value value = -VALUE_INFINITE;
    int count = 0;
    int quiet = 0;
    void record(Value score, bool checking) {
        if (score < value) return;
        if (score > value) {
            count = quiet = 0;
            value = score;
        }
        ++count;
        if (!checking) ++quiet;
    }
};

struct Choice {
    std::vector<Move> pv;
    Value value = VALUE_ZERO;
    int depth = 0;
    Starts starts{};
    Merit cost{};
    int effect = 0;
    bool temporary = false;

    // Recompute the comparison with the original threat when the next
    // MultiPV row arrives. Its arrival can change the reference distance.
    int adjusted = 0;
    Starts actual{};
};

// [CORALIA 追加] 通常探索の結果を候補手の提示と着手のために並べ替える。NAGISA の RootMoves の探索順はここでは変えない。
struct Decision {
    using Line = std::vector<Move>;
    using List = std::vector<Choice>;

    bool enabled = false;
    bool trace = false;
    bool collect = false;
    size_t requested = 0;
    List rows, candidates;
    Line omitted;  // root aliases for this completed CORALIA ranking only
    Starts reply;

    bool loss() const { return !rows.empty() && is_mated(rows.front().value); }
    bool allReturned(size_t n, int depth) const {
        return loss() && candidates.size() == n &&
            std::all_of(candidates.begin(), candidates.end(),
                        [depth](const Choice& r) { return r.depth == depth; });
    }

    void beginPass() { pass.clear(); }
    void observe(Move move, Value value, const Search::PVMoves& tail) {
        Choice result;
        result.pv.push_back(move);
        append(result.pv, tail);
        result.value = value;
        if (reply.value == -value) result.starts = reply;
        pass.emplace_back(std::move(result));
    }

    // Called on the main search thread at the end of a completed root
    // pass. The index refers to the *ordinary* MultiPV list.
    bool update(Position& pos, const Search::RootMoves& roots, size_t index, int depth) {
        if (!enabled || index >= roots.size() || !usable(roots.front())) return false;

        // A defense can have a known losing line before the last escape
        // is refuted. Keep these for the first ranking, in this go only.
        for (size_t i = 0; i <= index; ++i) {
            const auto& rm = roots[i];
            if (!usable(rm)) continue;
            auto old = locate(previousLosses, rm.pv.front());
            if (!is_mated(rm.score)) {
                if (old != previousLosses.end()) previousLosses.erase(old);
            } else if (old == previousLosses.end()) {
                previousLosses.emplace_back(copy(rm, depth));
            } else *old = copy(rm, depth);
        }

        // [CORALIA 追加] 最上位の手が通常探索の mate の範囲を外れたら、専用の順位を取り消す。
        const Value best = roots.front().score;
        if (!is_mate_or_mated(best)) {
            const bool changed = !rows.empty();
            rows.clear();
            omitted.clear();
            candidates.clear();
            collect = false;
            return changed;
        }

        const bool win = best > VALUE_ZERO;
        const bool checked = pos.in_check();
        const bool expanded = loss() && (index == 0 || collect);
        if (index == 0 || (!candidates.empty() && (candidates.front().value > VALUE_ZERO) != win))
            candidates.clear();
        if (!index && !win && !expanded)
            for (const auto& old : previousLosses) merge(pos, old, depth, win);
        if (!index || collect)
            for (auto& observed : pass) merge(pos, std::move(observed), depth, win);

        // When the first losing PV is discovered during a MultiPV pass,
        // the next pass can collect the other replies at this same depth.
        collect = !index && !win && !expanded;
        for (size_t i = 0; i <= index; ++i) {
            const auto& rm = roots[i];
            if (!usable(rm)) continue;
            if (win ? is_mate(rm.score) : is_mated(rm.score)) {
                merge(pos, copy(rm, depth), depth, win);
            } else {
                auto it = locate(candidates, rm.pv.front());
                if (it != candidates.end()) candidates.erase(it);
            }
        }

        const bool quietDefense = !win && !checked;
        rank(pos,win,checked);

        // [CORALIA 追加] 成・不成が同一手順で詰み上がる場合だけ不成の表示を省き、空いた枠を通常探索の候補で補う。
        // Keep both records for the next depth. Remove a twin from the
        // ranked view only when the two complete lines agree through mate.
        omitted.clear();
        List next;
        for (const auto& c : candidates) {
            const auto first=c.pv.front();
            if (!first.is_promote() && !first.is_drop()
                && int(c.pv.size())==VALUE_MATE-std::abs(int(c.value))
                && std::any_of(candidates.begin(),candidates.end(),[&](const Choice& other) {
                    return other.value==c.value && sameContinuation(c.pv,other.pv);
                })) {
                omitted.push_back(first);
                continue;
            }
            if (next.size()<requested) next.push_back(c);
        }
        for (size_t i = 0; i <= index && next.size() < requested; ++i) {
            const auto& rm = roots[i];
            if (!usable(rm) || has(omitted,rm.pv.front())
                || locate(next, rm.pv.front()) != next.end()) continue;
            auto fallback = copy(rm, depth);
            fallback.value = rm.uciScore;
            next.emplace_back(std::move(fallback));
        }
        const bool changed = rows.size() != next.size() ||
            !std::equal(rows.begin(), rows.end(), next.begin(), [](const Choice& a, const Choice& b) {
                return a.value == b.value && a.pv == b.pv;
            });
        rows.swap(next);
        if (trace && !rows.empty() && (changed || index + 1 == std::min(requested, roots.size())
                                       || allReturned(roots.size(), depth)))
            diagnostics(win, quietDefense, depth);
        return changed;
    }

    // [CORALIA 追加 0.3.5] 途中局面も初手と同じ比較関数を使う。
    // 入力はその局面での合法性を照合した通常探索の候補か、確認済みの寄せ。
    void add(Position& pos, Choice c, bool win) {
        prepare(pos,c,win);
        candidates.emplace_back(std::move(c));
    }
    static bool mateNext(Position& pos, Choice& c) {
        c.starts=finishes(pos,&c);
        return c.starts.count!=0;
    }
    void rank(Position& pos,bool win,bool checked) {
        // [CORALIA 追加] 必至をかけられた側の受けは、相手の元の寄せに対する効果を比較する。
        // 手数を延ばす受けのうち、ただで取られて元の筋が残る一時的な受けを次点にする。
        const bool quietDefense = !win && !checked;
        if (quietDefense) {
            buildReference(pos);
            for (auto& r : candidates) compareThreats(pos, r);
        }
        const int reference = threats.empty() ? 0 : int(threats.front().size()) + 1;
        auto priority = [reference](const Choice& r) {
            if (r.effect > reference) return r.temporary ? 2 : 3;
            return r.effect == reference ? 1 : 0;
        };
        // [CORALIA 追加] 攻めは短く、受けは長く粘る順。王手を受けていない側の守備では、優先度と補正手数が同じとき、
        // 相手の寄せの初手が少ない受けを優先し、未観測を 0 通りとして優遇しない。
        std::stable_sort(candidates.begin(), candidates.end(),
            [&](const Choice& a, const Choice& b) {
                if (quietDefense && priority(a) != priority(b)) return priority(a) > priority(b);
                if (a.effect != b.effect) return win ? a.effect < b.effect : a.effect > b.effect;
                if (win) return Merit::attack(a.cost, b.cost);
                if (quietDefense) {
                    // No observation means unknown, not that no attack exists.
                    const int left = a.starts.count ? a.starts.count : INT_MAX;
                    const int right = b.starts.count ? b.starts.count : INT_MAX;
                    if (left != right) return left < right;
                    if (a.temporary != b.temporary) return !a.temporary;
                }
                return Merit::defense(a.cost, b.cost);
            });

    }

   private:
    List pass, previousLosses;
    std::vector<Line> threats;
    std::map<u32, Line> originalReplies;

    static List::iterator locate(List& list, Move first) {
        return std::find_if(list.begin(), list.end(),
            [first](const Choice& c) { return c.pv.front() == first; });
    }
    template<typename PV>
    static void append(Line& dst, const PV& pv) {
        for (Move m : pv) {
            if (!m.is_ok()) break;
            dst.push_back(m);
        }
    }
    static bool usable(const Search::RootMove& root) {
        return !root.is_inexact() && is_valid(root.score) && std::abs(int(root.score)) < VALUE_INFINITE
            && !root.pv.empty() && root.pv.front().is_ok();
    }
    static Choice copy(const Search::RootMove& root, int depth) {
        Choice item;
        append(item.pv, root.pv);
        item.value = root.score;
        item.depth = depth;
        return item;
    }
    static bool terminal(Position& pos) {
        return pos.in_check() && !MoveList<LEGAL_ALL>(pos).size();
    }

    void merge(Position& pos, Choice entry, int depth, bool win) {
        if (entry.pv.empty() || !entry.pv.front().is_ok() || !is_valid(entry.value)
            || std::abs(int(entry.value)) >= VALUE_INFINITE
            || !(win ? is_mate(entry.value) : is_mated(entry.value))) return;
        auto it = locate(candidates, entry.pv.front());
        if (it != candidates.end()) {
            // Retain an already observed shorter refutation at this depth.
            if (!win && it->depth == depth && it->value < entry.value) return;
            if (it->value == entry.value) {
                if (it->pv == entry.pv && it->actual.count >= entry.starts.count) {
                    if (!entry.depth || entry.depth == depth) it->depth = depth;
                    return;
                }
                if (!entry.starts.count) entry.starts = it->actual;
            }
        }
        if (!entry.depth) entry.depth = depth;
        prepare(pos, entry, win);
        if (it == candidates.end()) candidates.emplace_back(std::move(entry));
        else *it = std::move(entry);
    }

    // [CORALIA 追加] 受けた直後に 1 手で詰む場合は、NAGISA の探索で最初に見つかった 1 手以外の詰みも数え直す。
    // When a defense loses in one more ply, enumerate the actual number
    // of mating moves, including underpromotions. The normal shortcut
    // finds only one such move. No recursive search is performed here.
    static Starts finishes(Position& pos, Choice* line = nullptr) {
        Starts found;
        Merit best;
        Move first = Move::none();
        auto examine = [&](Move m) {
            if (!pos.legal(m)) return;
            {
                Step after(pos, m);
                if (!terminal(pos)) return;
            }
            if (line) {
                Merit metric(pos, Line{m}, true);
                if (!found.count || Merit::attack(metric, best)) {
                    first = m;
                    best = metric;
                }
            }
            found.record(line ? -line->value : mate_in(2), true);
        };
        if (pos.in_check()) {
            for (Move m : MoveList<LEGAL_ALL>(pos))
                if (pos.gives_check(m)) examine(m);
        } else {
            for (Move m : MoveList<CHECKS_ALL>(pos)) examine(m);
        }
        if (line && first.is_ok()) line->pv = {line->pv.front(), first};
        return found;
    }

    // [CORALIA 追加] 受け側の王手と相手の応手で増えた 2 手を比較用の距離から差し引く。逆王手を受けた時点で補正を止める。
    // この補正で評価値や表示手数を変更せず、王手による実際の受けの効果は compareThreats で調べる。
    // A checking move answered without countercheck uses two plies
    // before the actual defensive decision. Subtract those pairs in the
    // comparison only. Never alter the original score or the displayed PV.
    static void prepare(Position& pos, Choice& item, bool win) {
        int distance = VALUE_MATE - std::abs(int(item.value));
        if (!win && distance == 2) {
            Step played(pos, item.pv.front());
            item.starts = finishes(pos, &item);
        }
        if (!win && !pos.in_check() && item.pv.size() > 1 && pos.gives_check(item.pv.front())) {
            if (distance != 2) item.starts = {};
            std::vector<StateInfo> states(item.pv.size());
            size_t n = 0;
            while (distance > 2 && n + 1 < item.pv.size() && pos.gives_check(item.pv[n])) {
                pos.do_move(item.pv[n], states[n]);
                ++n;
                const bool counter = pos.gives_check(item.pv[n]);
                pos.do_move(item.pv[n], states[n]);
                ++n;
                if (counter) break;
                distance -= 2;
            }
            while (n) pos.undo_move(item.pv[--n]);
        }
        item.cost = Merit(pos, item.pv, win);
        item.actual = item.starts;
        item.adjusted = item.effect = distance;
    }

    // A null move here merely gives the other side the turn to test a
    // known line. It must never be played or returned as part of the PV.
    struct OtherTurn {
        Position& pos;
        StateInfo state;
        explicit OtherTurn(Position& p) : pos(p) { pos.do_null_move(state); }
        ~OtherTurn() { pos.undo_null_move(); }
    };
    static bool stillWorks(Position& pos, const Line& line) {
        std::vector<StateInfo> states(line.size());
        size_t n = 0;
        bool ok = true;
        for (Move m : line) {
            if (!pos.pseudo_legal_s<true>(m) || !pos.legal(m)) {
                ok = false;
                break;
            }
            pos.do_move(m, states[n++]);
            if (repeat(pos)) {
                ok = false;
                break;
            }
        }
        ok = ok && terminal(pos);
        while (n) pos.undo_move(line[--n]);
        return ok;
    }

    // [CORALIA 追加] 受け方が盤面を変えないと仮定し、既知の読み筋から元の局面でも成立する最短の寄せを比較基準にする。
    // Shortest observed continuations that still work if the losing side
    // makes no change to the board. This is a comparison, not a mate test.
    void buildReference(Position& pos) {
        threats.clear();
        originalReplies.clear();
        OtherTurn attack(pos);
        for (const auto& row : candidates) {
            if (row.pv.size() < 2 || int(row.pv.size()) != VALUE_MATE + row.value) continue;
            if (!threats.empty() && row.pv.size() > threats.front().size() + 1) continue;
            Line tail(row.pv.begin() + 1, row.pv.end());
            if (std::find(threats.begin(), threats.end(), tail) != threats.end()
                || !stillWorks(pos, tail)) continue;
            if (!threats.empty() && tail.size() < threats.front().size()) threats.clear();
            threats.emplace_back(std::move(tail));
        }
        for (const auto& line : threats) {
            auto entry = originalReplies.emplace(line.front().to_u32(), Line{});
            if (!entry.second) continue;
            Step first(pos, line.front());
            for (Move m : MoveList<LEGAL_ALL>(pos)) entry.first->second.push_back(m);
        }
    }

    // A checking capture may supply a new interposition or escape even
    // when the old continuation can still be played move for move.
    bool anyUnchangedThreat(Position& pos) const {
        OtherTurn attack(pos);
        for (const auto& line : threats) {
            if (!stillWorks(pos, line)) continue;
            const auto& before = originalReplies.at(line.front().to_u32());
            Step first(pos, line.front());
            bool extra = false;
            for (Move m : MoveList<LEGAL_ALL>(pos)) {
                if (std::find(before.begin(), before.end(), m) == before.end()) {
                    extra = true;
                    break;
                }
            }
            if (!extra) return true;
        }
        return false;
    }
    bool disposable(Position& pos, Square square) const {
        if (!pos.attackers_to(pos.side_to_move(), square)) return false;
        for (Move m : MoveList<LEGAL_ALL>(pos)) {
            if (m.to_sq() != square || pos.gives_check(m)) continue;
            Step replyMove(pos, m);
            if (repeat(pos)) continue;
            bool recapture = false;
            for (Move back : MoveList<LEGAL_ALL>(pos)) {
                if (back.to_sq() == square) {
                    recapture = true;
                    break;
                }
            }
            if (!recapture && anyUnchangedThreat(pos)) return true;
        }
        return false;
    }

    // [CORALIA 追加] 王手は応手後まで進め、元の寄せが残るか、新たな受けが生まれたか、相手に 1 手詰があるかを調べる。
    // 非王手は着手直後に、駒をただで取られて元の寄せが残る一時的な受けかを調べる。
    void compareThreats(Position& pos, Choice& r) const {
        r.temporary = false;
        r.effect = r.adjusted;
        r.starts = r.actual;
        if (r.pv.size() < 2 || r.effect < 2) return;
        const int reference = threats.empty() ? INT_MAX : int(threats.front().size()) + 1;
        const Move move = r.pv.front();
        const bool capture = pos.capture(move);
        Step defense(pos, move);
        if (!pos.in_check()) {
            if (!capture && r.effect > reference) r.temporary = disposable(pos, move.to_sq());
            return;
        }
        Step answer(pos, r.pv[1]);
        if (pos.in_check()) return;
        {
            OtherTurn attack(pos);
            Starts immediate = finishes(pos);
            if (immediate.count) {
                r.effect = 2;
                r.starts = immediate;
                return;
            }
        }
        if (r.effect >= reference && anyUnchangedThreat(pos)) {
            r.effect = reference;
            r.starts = {};
        }
    }

    void diagnostics(bool win, bool quietDefense, int depth) const {
        if (quietDefense) {
            sync_cout << "info string CORALIA observed before "
                      << (threats.empty() ? 0 : threats.front().size()) << "/" << originalReplies.size()
                      << " after " << rows.front().effect - 1 << "/" << rows.front().starts.count
                      << " depth " << depth << sync_endl;
        }
        int rank = 0;
        for (const auto& r : rows) {
            ++rank;
            if (!r.effect) continue;
            sync_cout << "info string CORALIA candidate " << rank
                      << " move " << USIEngine::move(r.pv.front())
                      << " distance " << (win ? r.effect : r.effect - 1)
                      << " starts " << r.starts.count << " quiet " << r.starts.quiet
                      << " restored " << int(r.temporary) << " material_loss " << r.cost.loss()
                      << " source normal depth " << depth << sync_endl;
        }
    }
};
static thread_local Decision current;

} // namespace YaneuraOu::Island
