// SPDX-License-Identifier: GPL-3.0
// CORALIA 0.3.0. Kakinoki, Computer Shogi (1990), §4.4.2, pp. 94–96.
// In particular, Fig. 4.9 is NOT an ineffective interposition.
#pragma once

#include "economy.h"
#include "../mate/mate.h"
#include "../movegen.h"
#include "../position.h"
#include <algorithm>
#include <array>
#include <set>
#include <functional>
#include <map>
#include <tuple>
#include <vector>

namespace YaneuraOu::Island {
namespace Interposition {

// [CORALIA 追加] NAGISA の合法手生成を使い、王手への応手から柿木方式で無駄合と証明できる手を選り分ける。
// 盤面・持ち駒・履歴を保って読み、合駒とその取りを手数から省けるかを調べる。
// All callers pass the original position, including both hands and its history.
// Depth means the number of moves beginning with the next *attacker* turn.
// The defender's initial evasion and any demonstrated null pairs cost zero.
// [CORALIA 試験] 同じ go 内・同じ初手局面のみ。中断した探索は
// その深さからやり直す。完了した応手と棄却済みの深さを再計算しない。
struct RootProgress {
    size_t ordinaryDone=0;
    int depth=0, exact=-1;
    // [CORALIA 1.0α4] 合駒の種類違いでは、別の枝で成功した王手を
    // 先に読む。保存するのは手だけ。判定は共有せず、必ず現局面で取り直す。
    Move preferred[1024]{};
};
class Proof {
    RootProgress* progress=nullptr;
    std::atomic<u64>* charge=nullptr;
    Budget& budget;
    u64 visits=0,hintVisits=0;
    bool interrupted = false;
    Hand reserved = HAND_ZERO;

    // [CORALIA 1.0-alpha2] 初手の無駄合の再検証だけで使う。既存の詰み探索器を借り、
    // 通常の無駄合判定には追加探索も予算の再設定も行わない。
    Mate::Dfpn::MateDfpnSolver* solver;
    const bool quickFlight;
    const int nonBlockCap;
    const u64 hintCap, unit;
    std::map<std::pair<Key, Hand>, Move> hints;

    void remember(Position& p, const std::shared_ptr<Mate::Dfpn::Solution>& node,
                  bool attacker, int ply) {
        if (!node || ply >= MAX_PLY || budget.expired()) return;
        Move m = p.to_move(Move16(node->move.to_u16()));
        if (!m.is_ok() || !p.pseudo_legal_s<true>(m) || !p.legal(m)) return;
        if (attacker) hints[{Key(p.key()), reserved}] = m;
        Step step(p,m);
        for (auto& child : node->children) remember(p, child, !attacker, ply + 1);
    }
    // 取り駒の使用を禁じた仮局面で得られる手は、指し手を調べる順序の参考に限る。
    // 採否は実際の盤面と持ち駒、全履歴に戻し、すべての応手を再検証して決める。
    void prepare(Position& p, int n, int ply) {
        if (!solver || n < 5 || !hintCap || budget.expired() || ply >= MAX_PLY) return;
        Piece board[81];
        for (int i = 0; i < 81; ++i) board[i] = p.piece_on(Square(i));
        Hand h[] = {p.hand_of(BLACK), p.hand_of(WHITE)};
        h[p.side_to_move()] = Hand(int(h[p.side_to_move()]) - int(reserved));
        StateInfo st;
        Position copy;
        if (copy.set(Position::sfen_from_rawdata(board,h,p.side_to_move(),p.game_ply()), &st)) return;
        solver->only(Move::none());
        solver->set_max_game_ply(p.game_ply() + n - 1);
        // [CORALIA 試験] 読み順の参考に使う探索も同じ枠から支払う。
        // df-pn は solver.count_in が既に work に加算、二重計上しない。
        u64 cap=std::min<u64>(hintCap,16384);
        if (progress) {
            cap=std::min<u64>(cap,budget.left);
            if (budget.until!=Budget::Clock::time_point::max()) {
                auto us=std::chrono::duration_cast<std::chrono::microseconds>(budget.until-Budget::Clock::now()).count();
                if (us<=5000) return;
                cap=std::min<u64>(cap,u64(us)/16);
            }
            if (cap<2 || budget.expired()) return;
        }
        const auto hintResult=solver->mate_dfpn(copy,cap);
        if (progress) budget.left-=std::min<u64>(solver->get_nodes_searched(),budget.left);
        hintVisits+=solver->get_nodes_searched();
        if (hintResult.is_ok() && !budget.expired()) {
            auto tree = solver->solution();
            if (tree && tree->children.size() == 1) remember(p, tree->children.front(), true, ply);
        }
    }

    // A run may reach the same hand and board by blocking in different
    // orders. Cache only the first two attacker levels of this one proof.
    // Check history before reuse, and disable caching on the FIRST repeat.
    // Thus a path spliced from cached results has at most three individually
    // repetition-free pieces. It cannot hide a fourth occurrence. Positions
    // already in the shared history are checked as well.
    using Entry = std::tuple<Key, Hand, int, int, int>;
    std::map<Entry, bool> answers;
    int level = 0;
    bool reuse = true;

    // [CORALIA 試験] 同じ盤面が存在し得る時だけ既存の履歴照合を行う。
    // 索引への衝突は再照合を増やすだけで、千日手判定の根拠には使わない。
    unsigned count[2048]{};
    static unsigned bucket(const StateInfo* st) {
        return (u64(st->board_key) >> 32) & 2047;
    }
    struct Mark {
        unsigned& x;
        explicit Mark(unsigned& n) : x(n) { ++x; }
        ~Mark() { --x; }
    };
    bool cycle(const Position& p) {
        if (!count[bucket(p.state())]) return false;
        if (!reuse) return repeat(p);
        auto base = p.state();
        auto at = base;
        for (int d = 2; d <= base->pliesFromNull; d += 2) {
            if (!at->previous || !at->previous->previous) break;
            at = at->previous->previous;
            if (at->board_key == base->board_key && at->hand == base->hand) {
                reuse = false;
                return repeat(p);
            }
        }
        return false;
    }

    bool halt(int ply) {
        if (interrupted || ply >= MAX_PLY || budget.stop())
            interrupted = true;
        else {
            ++visits;
            if (charge && !ledger) charge->fetch_add(1, std::memory_order_relaxed);
        }
        return interrupted;
    }

    // In a legal evasion, an ordinary piece moving to a vacant square is
    // necessarily blocking the checking line. This includes promotion.
    static bool block(const Position& p, Move m) {
        return m.is_drop() || (p.empty(m.to_sq()) &&
                               type_of(p.moved_piece_before(m)) != KING);
    }

    bool available(const Position& p, Move m) const {
        if (!m.is_drop()) return true;
        PieceType pt = m.move_dropped_piece();
        return hand_count(p.hand_of(p.side_to_move()), pt) > hand_count(reserved, pt);
    }

    // Existential attacker node. CHECKS_ALL includes optional non-promotions
    // and filters pseudo-illegal replies to a countercheck.
    bool win(Position& p, int limit, int ply) {
        if (halt(ply) || cycle(p)) return false;
        Mark mark(count[bucket(p.state())]);
        if (!reuse || level >= 2) return checks(p, limit, ply);
        const Entry key{Key(p.key()), reserved, limit, ply, level};
        auto i = answers.find(key);
        if (i != answers.end()) return i->second;
        ++level;
        const bool result = checks(p, limit, ply);
        --level;
        if (reuse && !interrupted) answers.emplace(key, result);
        return result;
    }

    // [CORALIA 試験] 王手後、玉をどかした占有状態で、王手後の玉の移動先を確認。
    // 王手駒が動いた元の利きは取り除き、移動後の利きを成・不成込みで別に加える。
    static bool hasFlight(const Position& p, Move m) {
        const auto us = p.side_to_move();
        const auto king = p.square<KING>(~us);
        const auto dst = m.to_sq();
        auto occ = (p.pieces() ^ king) | dst;
        auto keep = p.pieces(us);
        if (!m.is_drop()) {
            occ ^= m.from_sq();
            keep ^= m.from_sq();
        }
        auto landing = kingEffect(king) & (~p.pieces(~us) | dst);
        landing &= ~effects_from(p.moved_piece_after(m), dst, occ);
        while (landing)
            if (!(p.attackers_to(us,landing.pop(),occ) & keep)) return true;
        return false;
    }

    bool checks(Position& p, int limit, int ply) {
        // 初手の基準手数を算出するときは、王手ごとに個別に上限を守る。
        auto tryCheck = [&](Move m) {
            if (!progress && solver && ply == 1) budget.left = unit;
            if (quickFlight && limit == 1 && hasFlight(p,m)) return false;
            Step check(p, m);
            return covered(p, limit == 1 ? 0 : limit - 2, ply + 1);
        };
        Move hint = Move::none();
        if (solver) {
            auto it = hints.find({Key(p.key()), reserved});
            if (it != hints.end()) {
                const auto m = it->second;
                if (available(p,m) && p.pseudo_legal_s<true>(m) && p.legal(m) && p.gives_check(m)) {
                    hint = m;
                    if (tryCheck(m)) return true;
                    if (interrupted) return false;
                }
            }
        }
        const auto contact = kingEffect(p.square<KING>(~p.side_to_move()));
        MoveList<CHECKS_ALL> legalCandidates(p);
        Move* preferred=nullptr;
        if (progress && !solver) {
            preferred=&progress->preferred[(u64(p.state()->board_key) >> 32) & 1023];
            // 索引が衝突しても、この局面で生成した王手だけを候補にする。
            const Move prior=*preferred;
            if (prior.is_ok() && std::find(legalCandidates.begin(),legalCandidates.end(),prior)!=legalCandidates.end()
                && available(p,prior) && p.legal(prior)) {
                hint=prior;
                if (tryCheck(hint)) return true;
                if (interrupted) return false;
            }
        }
        // Contact checks by drops and promotions tend to have fewer replies.
        for (int group = 0; group < 3; ++group) {
            for (Move m : legalCandidates) {
                const int order = !(contact & m.to_sq()) ? 2
                                  : (m.is_drop() || m.is_promote()) ? 0 : 1;
                if (group != order || m == hint || !available(p, m) || !p.legal(m)) continue;
                if (tryCheck(m)) {
                    if (preferred) *preferred=m;
                    return true;
                }
                if (interrupted) return false;
            }
        }
        return false;
    }

    // [CORALIA 追加] 合駒以外の応手ごとに攻め方が詰ませられる手数を調べ、最も長く粘れる応手を基準にする。
    // 合駒以外の応手がなければ基準は 0 手。調査未完了の -1 は除外の根拠に使わない。
    // Compute N from the actual shortest continuations after all non-blocks.
    // The longest one sets the threshold. If no such reply exists, N = 0.
    // A partially searched depth must never raise N.
    int baseline(Position& p, const MoveList<LEGAL_ALL>& evasions, int limit, int ply) {
        auto* saved = ply==0 ? progress : nullptr;
        if (saved && saved->exact>=0) return saved->exact;
        int n = saved ? saved->depth : 0;
        size_t index=0;
        for (Move m : evasions) {
            if (block(p, m)) continue;
            if (saved && index++ < saved->ordinaryDone) continue;
            if (!limit) return -1;
            Step ordinary(p, m);
            n = std::max(n, 1);
            while (true) {
                if (!ply && solver) {
                    if (!progress) budget.left = unit;
                    // 通常の証明の上限は手掛かりを求める順序にだけ使用する。
                    // 無駄合を含めた上限で基準 N を決定したり枝を捨てたりしない。
                    if (n >= nonBlockCap - 2 || n >= 7) prepare(p, n, ply + 1);
                }
                if (saved) saved->depth=n;
                if (win(p, n, ply + 1)) {
                    if (saved) ++saved->ordinaryDone;
                    break;
                }
                if (interrupted || n + 2 > limit) return -1;
                n += 2;
            }
        }
        if (saved) saved->exact=n;
        return n;
    }

    // The block has already been played. Any legal checking capture on
    // [CORALIA 追加] 合駒を王手で取り、取った一枚を使わずに基準手数以内で詰ませられるかを検証する。
    // reserved は駒種別の使用禁止枚数。もともと持っていた同種の駒は使える。
    // its square can witness the claim. Reserve just the captured copy.
    // The attacker may still drop another copy already held or later won.
    bool neutralized(Position& p, Square square, int n, int ply) {
        if (halt(ply) || cycle(p)) return false;
        Mark mark(count[bucket(p.state())]);
        PieceType pt = raw_type_of(p.piece_on(square));
        for (Move take : MoveList<CHECKS_ALL>(p)) {
            if (take.to_sq() != square || !p.legal(take)) continue;
            Step capture(p, take);
            add_hand(reserved, pt);
            if (solver && ply <= 3 && n >= 5) {
                for (Move reply : MoveList<LEGAL_ALL>(p)) {
                    if (budget.expired()) break;
                    Step evasion(p, reply);
                    prepare(p, n, ply + 2);
                }
            }
            bool proved = covered(p, n, ply + 1);
            sub_hand(reserved, pt);
            if (proved) return true;
            if (interrupted) return false;
        }
        return false;
    }

    // [CORALIA 1.0β2] 詰み上がりの連続合。攻方は合駒を取る一手だけを指すので、
    // この区間では攻方の持駒が一枚ずつ増え、同一局面には戻らない。
    // 同じ判定内で同じ盤面・持駒・手番・手数の証明だけを再利用する。
    using EndKey=std::tuple<std::array<Piece,81>,Hand,Hand,Color,int>;
    std::set<EndKey> terminalWins;
    bool terminalRoot=false;

    // Universal defender node after a check. A real block costs two plies
    // including the next attacker move. A null pair must stay within the
    // *local* N, which may be strictly less than the caller's allowance.
    bool covered(Position& p, int limit, int ply) {
        // 残り 0 手で玉の合法な逃げがあれば、合駒を列挙するまでもなく不成立。
        // Position::legal と同じく、玉が移動前に遮っていた利きも調べる。
        if (!limit && quickFlight && p.in_check()) {
            auto us = p.side_to_move();
            auto king = p.square<KING>(us);
            auto dest = kingEffect(king) & ~p.pieces(us);
            while (dest) if (!p.effected_to(~us, dest.pop(), king)) return false;
        }
        if (halt(ply) || cycle(p) || !p.in_check()) return false;
        Mark mark(count[bucket(p.state())]);
        MoveList<LEGAL_ALL> replies(p);
        if (!replies.size()) return true;
        if (!limit) {
            for (Move m : replies) if (!block(p,m)) return false;
            // N=0 では攻方に駒を打つ手番がなく、取得駒の利用もない。
            EndKey key;
            if (terminalRoot && reuse) {
                auto& board=std::get<0>(key);
                for (int i=0;i<81;++i) board[i]=p.piece_on(Square(i));
                std::get<1>(key)=p.hand_of(BLACK);
                std::get<2>(key)=p.hand_of(WHITE);
                std::get<3>(key)=p.side_to_move();
                std::get<4>(key)=ply;
                if (terminalWins.count(key)) return true;
            }
            for (Move m : replies) {
                Step answer(p,m);
                if (!neutralized(p,m.to_sq(),0,ply+1)) return false;
            }
            if (terminalRoot && reuse && !interrupted) terminalWins.insert(key);
            return !interrupted;
        }
        bool hasBlocks = std::any_of(replies.begin(), replies.end(),
                                     [&](Move m) { return block(p, m); });
        if (!hasBlocks) {
            if (!limit) return false;
            for (Move m : replies) {
                Step answer(p, m);
                if (!win(p, limit, ply + 1)) return false;
            }
            return true;
        }
        const int n = baseline(p, replies, limit, ply);
        if (n < 0) return false;
        for (Move m : replies) {
            if (!block(p, m)) continue;
            Step answer(p, m);
            // [CORALIA 1.0-alpha2] 最初の合駒を取った直後に再び合駒が続く場合、
            // 各応手を個別に検証する。通常の手数でも収まる証明があれば
            // そこでこの応手の検証は完了し、さらに無駄合かどうかを問う必要はない。
            if (!progress && solver && ply == 2) budget.left = unit;
            if (solver && limit && hints.count({Key(p.key()), reserved})) {
                if (win(p, limit, ply + 1)) continue;
                if (interrupted) return false;
            }
            if (neutralized(p, m.to_sq(), n, ply + 1)) continue;
            if (!limit || interrupted || !win(p, limit, ply + 1)) return false;
        }
        return true;
    }

public:
    void shared(RootProgress& saved, std::atomic<u64>& counter) {
        progress=&saved; charge=&counter;
    }
    u64 used() const { return visits+hintVisits; }
    u64 hintUsed() const { return hintVisits; }
    explicit Proof(Budget& b, Mate::Dfpn::MateDfpnSolver* dfpn = nullptr,
                   int cap = 0, u64 hintNodes = 0, bool fast = false)
        : budget(b), solver(dfpn), quickFlight(fast || dfpn), nonBlockCap(cap), hintCap(hintNodes), unit(b.left) {}

    // [CORALIA 1.0β2] 詰み上がり専用。合駒以外が一手でもあれば対象外。
    // 全合駒に対し、同じ升で取る王手だけで詰むときに限って成立する。
    // 逃げ・取り・有効合・打ち切りのどれか一つでもあれば一手も除かない。
    bool terminal(Position& p,const MoveList<LEGAL_ALL>& replies) {
        if (!p.in_check() || !replies.size() || repeat(p)) return false;
        for (Move m : replies) if (!block(p,m)) return false;
        auto at=p.state();
        for (int i=0; i<p.state()->pliesFromNull && at->previous; ++i) {
            at=at->previous;
            ++count[bucket(at)];
        }
        terminalRoot=true;
        return covered(p,0,0);
    }

    // [CORALIA 1.0-alpha2] 基準の確定に至らなければ全合駒、個別の中断なら
    // その手と未検証の手を pending に残す。中断は無駄合・有効の根拠に使わない。
    Path findAfterMate(Position& p, Path* pending = nullptr, const Path* priority = nullptr,
              const std::function<void(Move)>& onHidden = {}) {
        Path result;
        if (!p.in_check()) { if (pending) pending->clear(); return result; }
        MoveList<LEGAL_ALL> replies(p);
        Path todo;
        for (Move m : replies) if (block(p,m)) todo.push_back(m);
        if (priority) {
            todo.erase(std::remove_if(todo.begin(),todo.end(),[&](Move m) {
                return std::find(priority->begin(),priority->end(),m)==priority->end();
            }),todo.end());
            auto index = [&](Move m) { return std::find(priority->begin(),priority->end(),m); };
            std::stable_sort(todo.begin(),todo.end(),[&](Move a,Move b){return index(a)<index(b);});
        }
        if (pending) *pending = todo;
        if (todo.empty()) return result;
        auto at=p.state();
        for (int i=0; i<p.state()->pliesFromNull && at->previous; ++i) {
            at=at->previous;
            ++count[bucket(at)];
        }
        if (halt(0) || cycle(p)) return result;
        Mark mark(count[bucket(p.state())]);
        const int n = baseline(p, replies, MAX_PLY - 1, 0);
        if (n < 0) return result;
        if (pending) pending->clear();
        for (Move m : todo) {
            if (!progress && solver) {
                budget.left = unit;
                interrupted = budget.expired();
            }
            if (!interrupted) {
                Step answer(p, m);
                if (neutralized(p, m.to_sq(), n, 1)) {
                    result.push_back(m);
                    // [CORALIA 1.0α4] 後続の重い合駒を待たず、確定した１手だけ通知。
                    if (onHidden) onHidden(m);
                }
            }
            if (interrupted && pending) pending->push_back(m);
        }
        return result;
    }
};
} // namespace Interposition

inline std::vector<Move> uselessAfterMate(Position& p, Budget& budget) {
    return Interposition::Proof(budget).findAfterMate(p);
}
} // namespace YaneuraOu::Island
