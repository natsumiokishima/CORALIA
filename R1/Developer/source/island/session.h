// SPDX-License-Identifier: GPL-3.0
// CORALIA 0.3.5 / ShogiIsland / 2026-12-25
#pragma once
#include "settings.h"
#include "../usi.h"
#include "refine.h"
#include "policy.h"
#include "resistance.h"
#include "guide.h"
#include "continuation.h"
#include "defense.h"
#include <mutex>
#include <condition_variable>
#include <thread>

namespace YaneuraOu::Island {
inline std::atomic<u64> game{0};
inline thread_local u64 savedGame=0;
// [CORALIA 1.0α9] Windows の LTO では、inline にすると初期化ルーチンをリンクできない。
// 使うソースは yaneuraou-search.cpp だけなので static で宣言する。
static thread_local Archive saved;
struct Session;
inline thread_local Session* active=nullptr;

// [CORALIA 追加] Rijin の通常探索と並行する詰み探索を、通常の go に対して管理する。
// ここで生成するのは検討・対局用の候補手と着手であり、go mate 専用の checkmate 応答は生成しない。
// [CORALIA 試験] 時間指定で初手の無駄合が保留の場合、最初の１割を過ぎたら
// 通常探索の補助３本は専用探索にCPUを譲る。主スレッドは検討を続ける。
// 証明不能、中断、再検査完了のいずれでも全員再開。ノード指定では従来の共通枠を使う。
inline bool allowOrdinary(Quota* q) {
    if (q->limit) return q->acquire(true,true);
    if (active || !q->pending->load()) return true;
    if (u64(now())<q->normalLimit) return true;
    while (q->pending->load()) {
        if (q->cancelled->load()) return false;
        std::this_thread::sleep_for(std::chrono::microseconds(100));
    }
    return !q->cancelled->load();
}
struct Session {
    Position& root;
    Search::SearchManager& mgr;
    const Search::LimitsType& limits;
    ThreadPool& pool;
    bool parallel,show,filter,ranking;
    int maximum,drawLimit,hash;
    int resign;
    bool filteredAll=false,diagnose=false;
    std::map<u16,int> tried;
    size_t count;
    u64 blockCap,nodeCap;
    Path allowed;
    // [CORALIA 1.0β2] 連続王手の証明が得られるまで、合駒は候補に残す。
    // 初期化後は証明スレッドだけが更新。通常探索中の rootMoves は変更しない。
    Path pendingBlocks;
    // [CORALIA 1.0α4] 並行探索開始後の除外は io を保持して更新し、
    // 通常探索の rootMoves を直接書き換えず、候補表示・着手へ同時に反映する。
    Path lateHidden;
    Interposition::RootProgress progress;
    bool dynamicRoot=false;
    Budget::Clock::time_point rootEnd = Budget::Clock::time_point::max();
    std::atomic<bool> rootPending{false};
    // [CORALIA R Edition 1.0α5] 深さ指定で通常探索と詰み探索の終了を調整する。
    // workerDone は両スレッドで共有し、settleEnd は主スレッドだけが使う。
    std::atomic<bool> workerDone{true};
    Budget::Clock::time_point settleEnd{};
    Quota quota;
    // CORALIA Linux 試験。GUIへの応答、全ワーカーの停止、証明の引継ぎに余裕を取る。
    std::condition_variable alarm;
    std::mutex alarmLock;
    bool disarmed=false;
    std::thread timer;
    void requestStop() {
        halt=true;
        solver.dfpn_stop(true);
    }
    void armTimer() {
        if (rootEnd==BClock::time_point::max()) return;
        timer=std::thread([this] {
            std::unique_lock<std::mutex> lock(alarmLock);
            if (!alarm.wait_until(lock,rootEnd,[this]{return disarmed;})) {
                // [CORALIA R] Rijin は pool.stop で未完了の反復を破棄する。
                pool.stop=true;
                requestStop();
            }
        });
    }
    static u64 fraction(u64 n, unsigned pct) {return n/100*pct+(n%100)*pct/100;}
    Budget share(bool early) {
        Budget b{early ? &pool.stop : &halt, ~u64(0)};
        if (limits.nodes) {
            const u64 used=early ? 0 : quota.used.load();
            b.left=used<limits.nodes ? fraction(limits.nodes-used,early?5:100) : 0;
        }
        auto now=Budget::Clock::now();
        if (rootEnd!=Budget::Clock::time_point::max()) {
            auto delta=rootEnd>now ? rootEnd-now : Budget::Clock::duration::zero();
            // 応答時間を既に控除。全応手を確認できた後は、検査完了か共通期限まで。
            b.until=early ? now+delta/100*5 : rootEnd;
        }
        return b;
    }
    static long long allowedUs(const Budget& b, Budget::Clock::time_point start) {
        if (b.until==Budget::Clock::time_point::max()) return -1;
        return std::max<long long>(0,std::chrono::duration_cast<std::chrono::microseconds>(b.until-start).count());
    }
    using BClock = Budget::Clock;
    void blockLog(const char* stage, BClock::time_point begin, u64 cap, long long micros,
                  const Interposition::Proof& test, const Path& hidden, const Path& pending) {
        if (!diagnose) return;
        auto duration=std::chrono::duration_cast<std::chrono::microseconds>(BClock::now()-begin).count();
        sync_cout << "info string BLOCKTEST " << stage << " cap " << cap << " us " << micros
                  << " spent " << test.used() << " hints " << test.hintUsed() << " duration " << duration
                  << " hidden [" << notation(hidden) << "] pending [" << notation(pending) << "]" << sync_endl;
    }
    bool allBlocksHidden=false,sentResign=false;
    List proofs, displayed;
    Path omitted;
    // Ordinary rows requested from the main worker, including replacements
    // for any promotion duplicates that actually occur in its top N.
    size_t ordinaryCount=0;
    bool attack=true;
    std::atomic<bool> halt{false},proved{false};
    std::atomic<u64> work{0};
    std::mutex io;
    std::thread thread;
    Mate::Dfpn::MateDfpnSolver solver{Mate::Dfpn::DfpnSolverType::Node32bit};
    Budget::Clock::time_point began=Budget::Clock::now();
    struct Row {
        Move move;
        Value value;
        std::string pv;
        int depth;
        int sel;
        std::string bound;
        // [CORALIA R] 通常 PV を無駄合判定で切らないため、予想手もそのまま渡す。
        bool suppressedPonder = false;
    };
    using Rows=std::vector<Row>;
    Rows ordinary;
    bool secondarySelected=false;
    Guides guides;
    Continuations continuations;
    DefenseReview defenseReview;
    std::map<std::pair<u16,u16>,std::pair<int,size_t>> checkedGuides;
    // [CORALIA 追加 0.3.4] 一局面だけで有効な全手の検証結果。第１候補と
    // bestmove が同じ確定結果を参照する。スレッドをまたぐ公開は io の中で行う。
    Rows alternatives;
    bool audited=false;
    Rows proveResignation(usize searched) {
        if (audited || !ranking || !current.loss() || proved || root.in_check()
            || !limits.searchmoves.empty() || allowed.empty()) return {};
        Budget b=clockBudget();
        auto available=nodeCap;
        if (limits.nodes) {
            const auto used=searched+work.load();
            if (used>=limits.nodes) return {};
            available=std::min<u64>(available,limits.nodes-used);
        }
        b.left=available;
        if (b.expired()) return {};
        audited=true;
        auto routes=Resistance(b,drawLimit).prove(root,std::min(maximum,drawLimit-root.game_ply()+1));
        if (!ledger) work+=available-b.left;
        if (routes.empty() || b.expired()) return {};
        Rows result;
        for (auto& r:routes) {
            const int d=int(r->line.size());
            auto pv=notation(r->line);
            if (pv.empty() || b.expired()) return {};
            result.push_back({r->line.front(),mated_in(d),std::move(pv),d,d,""});
            if (result.size()+1>=count) break;
        }
        if (diagnose) sync_cout << "info string CORALIA verified no effective defense; alternatives "
                              << routes.size() << sync_endl;
        return result;
    }
    Path decision;
    Value decisionScore=VALUE_NONE;  // [CORALIA 変更] 順位の再照合後も初手と同じ行の値を保持。
    usize nodes=0;
    int hashfull=0;
    Session(Position& p, Search::RootMoves& moves, Search::SearchManager& manager,
            const OptionsMap& o, const Search::LimitsType& l, ThreadPool& workers)
      :root(p),mgr(manager),limits(l),pool(workers),parallel(true),
       show(false),filter(true),ranking(true),maximum(MaxPly),
       drawLimit(manager.search_options.max_moves_to_draw),hash(HashMB),
       count(int(o["MultiPV"])),blockCap(BlockCap),nodeCap(MaxNodes) {
        active=this;
        // TLS は主スレッドと証明スレッドで別々。通常探索は全員がpool上の同じ枠を見る。
        if (limits.nodes && !mgr.ponder) {
            quota.limit=limits.nodes;
            quota.normalLimit=fraction(limits.nodes,10);
            quota.pending=&rootPending; quota.cancelled=&pool.stop;
            quota.auxiliary=&work;
            pool.coraliaQuota=ledger=&quota;
            ordinarySide=false; // 予備判定は通常探索の枠を使わない
        }
        if (limits.movetime && !mgr.ponder) {
            const TimePoint ms=limits.movetime;
            const auto reserve=std::min<TimePoint>(ms/4,std::clamp<TimePoint>(ms/20,20,60));
            rootEnd=BClock::time_point(std::chrono::milliseconds(limits.startTime+ms-reserve));
        }
        resign=int(o["ResignValue"]);
        current=Decision{};
        current.enabled=ranking;
        current.requested=count;
        ordinaryCount=count;
        diagnose=current.trace=traceEnabled();
        // [CORALIA 追加] 新しい対局では前局の証明を破棄する。並行探索が有効で履歴と条件が一致するときだけ証明を引き継ぐ。
        if (savedGame!=game.load()) { saved.clear(); nextGuides.clear(); }
        savedGame=game.load();
        bool terminalKnown=false;
        if (parallel) {
            Record r(root,filter,maximum,drawLimit);
            for (auto& g:nextGuides) if (g.record==r) {
                if (diagnose) sync_cout << "info string CORALIA hint inherited ply "
                                        << p.game_ply() << " length " << g.hint.length << sync_endl;
                guides.remember(std::move(g.hint));
            }
            for (auto& c:saved) if (c.record==r) {
                proofs=c.list;
                attack=c.attack;
                terminalKnown=!attack && proofs.empty();
                break;
            }
        }
        saved.clear();
        nextGuides.clear();
        // [CORALIA 追加] 通常探索の全スレッドで初手の除外を統一する。無駄合のほか、連続王手の千日手で負ける王手と重複手を除く。
        // Apply the same root set to every Rijin worker before Lazy SMP starts.
        Path hidden;
        if (p.in_check() && filter) {
            dynamicRoot=!mgr.ponder && (limits.nodes || limits.movetime || limits.infinite);

            const MoveList<LEGAL_ALL> replies(p);
            for (Move m:replies) if (isBlock(p,m)) pendingBlocks.push_back(m);
            // [CORALIA 1.0β2] 直前の王手に対する全合法応手が合駒の場合だけ、
            // N=0 の詰み上がりを調べる。途中局面の判定は defend の証明後だけ。
            if (!pendingBlocks.empty() && pendingBlocks.size()==replies.size()) {
                auto b=dynamicRoot && !limits.infinite ? share(true) : clockBudget();
                // [CORALIA 1.0β2] 全応手が合駒の go nodes に限り、詰み上がりの初回検査に
                // 通常探索用の１割を残して最大 BlockCap まで追加配分。総枠の計上は共通。
                if (dynamicRoot && limits.nodes && !limits.infinite && !limits.movetime && !limits.depth)
                    b.left=std::max(b.left,std::min<u64>(blockCap,fraction(limits.nodes,90)));
                const auto start=BClock::now();
                if (dynamicRoot && limits.movetime && !limits.nodes && !limits.infinite && start<rootEnd) {
                    int pct=std::min(25,5+int(pendingBlocks.size()));
                    b.until=start+(rootEnd-start)/100*pct;
                }
                const auto cap=b.left;
                Interposition::Proof end(b,nullptr,0,0,true);
                end.shared(progress,work);
                if (terminalKnown || end.terminal(p,replies)) {
                    hidden.swap(pendingBlocks);
                    if (terminalKnown && diagnose)
                        sync_cout << "info string CORALIA terminal inherited" << sync_endl;
                    if (diagnose) sync_cout << "info string CORALIA terminal blocks verified" << sync_endl;
                    blockLog("terminal",start,cap,allowedUs(b,start),end,hidden,pendingBlocks);
                }
            }
            // 引き継いだ玉方の証明木から既に除外された無駄合は戻さない。
            if (!proofs.empty() && !attack)
                for (Move m:pendingBlocks) if (!child(proofs,m)) hidden.push_back(m);
        }
        ordinarySide=true;
        auto old=moves.size();
        Path listed;
        moves.erase(std::remove_if(moves.begin(),moves.end(),[&](auto& r){
            Move m=r.pv.front();
            if (has(hidden,m) || forbidden(p,m) || has(listed,m)) return true;
            listed.push_back(m);
            return false;
        }),moves.end());
        filteredAll=old && moves.empty();
        // [CORALIA 1.0α7] 初回の除外で候補が尽きたときだけ、盤上の全合法応手と照合。
        // searchmoves の限定や連続王手の千日手による除外を、全応手が無駄合との証明に使わない。
        if (filteredAll && !hidden.empty()) {
            const MoveList<LEGAL_ALL> replies(p);
            allBlocksHidden = replies.size() != 0 && std::all_of(replies.begin(), replies.end(),
                [&](Move m) { return has(hidden, m); });
        }
        if (moves.size()!=old)
            for (auto&& t:pool) if (&t->worker->rootMoves!=&moves) t->worker->rootMoves=moves;
        allowed=std::move(listed);
        // [CORALIA 変更] 初手指定がない場合、並行探索に加えて、並行探索オフでの玉方の
        // 連続王手の検証にも通常探索が省く不成を含める。通常探索自体の指し手は変えない。
        // Optional non-promotions can be absent from the ordinary root set.
        if ((parallel || (!show && p.in_check())) && limits.searchmoves.empty())
            for (Move m:MoveList<LEGAL_ALL>(p))
                if (!has(allowed,m) && !has(hidden,m) && !forbidden(p,m) &&
                    (p.in_check() || p.gives_check(m))) allowed.push_back(m);
        proofs.erase(std::remove_if(proofs.begin(),proofs.end(),[&](auto& r){
            return !has(allowed,r->line.front());
        }),proofs.end());
        pendingBlocks.erase(std::remove_if(pendingBlocks.begin(),pendingBlocks.end(),
            [&](Move m){return !has(allowed,m);}),pendingBlocks.end());
        if (proofs.empty()) attack=true;
        // [CORALIA 1.0β2] 時計使用時も早期終了用に保留を共有。確認の開始条件は変えない。
        rootPending=(dynamicRoot || limits.depth || (limits.use_time_management() && !limits.ponderMode))
                    && !pendingBlocks.empty();
        if (rootPending && !limits.nodes && limits.movetime) {
            quota.pending=&rootPending; quota.cancelled=&pool.stop;
            quota.normalLimit=limits.startTime+limits.movetime/10;
            pool.coraliaQuota=&quota;
        }
    }
    // [CORALIA 追加] 無駄合の判定に、Rijin の時間管理が定めた期限または movetime と停止信号を反映する。
    Budget clockBudget() const {
        Budget b{&pool.stop,blockCap};
        if (rootEnd!=BClock::time_point::max()) { b.until=rootEnd; return b; }
        if (!mgr.ponder && (limits.movetime || limits.use_time_management())) {
            auto ms=limits.movetime ? limits.movetime : mgr.tm.maximum();
            // [CORALIA 変更] Rijin の check_time と同じ起点で最大時間と終了予定時刻を比較する。
            ms-=mgr.tm.elapsed_time();
            if (mgr.tm.search_end) ms=std::min<TimePoint>(ms,mgr.tm.search_end-mgr.tm.elapsed_time());
            b.until=Budget::Clock::now()+std::chrono::milliseconds(ms);
        }
        return b;
    }
    bool stopped() const {return halt || pool.stop || (quota.limit && quota.exhausted());}
    ~Session(){
        join();
        if (diagnose && quota.limit)
            sync_cout << "info string QUOTA final " << quota.used.load()
                      << " ordinary " << pool.nodes_searched() << " work " << work.load() << sync_endl;
        pool.coraliaQuota=nullptr;
        ledger=nullptr; ordinarySide=false;
        active=nullptr;
    }
    // [CORALIA R Edition 1.0α5] Claude版α4の深さ指定時の待機を移植。
    // 通常探索が先に指定深さに達しても、証明後の受けの比較を途中で切らない。
    // 未証明なら通常探索のノード数まで。合駒を含む根では元の初回検査枠も使う。
    // 追加の待機は通常探索の所要時間と１秒の長い方まで。stop 時は外側で中断。
    bool settling() {
        // use_time_management() は depth と時計を併記しても false になる。
        if (!limits.depth || limits.nodes || limits.movetime || limits.infinite
            || limits.ponderMode || limits.mate || limits.perft || limits.rtime
            || limits.time[BLACK] || limits.time[WHITE] || limits.inc[BLACK] || limits.inc[WHITE]
            || limits.byoyomi[BLACK] || limits.byoyomi[WHITE] || workerDone) return false;
        const auto now=BClock::now();
        if (settleEnd==BClock::time_point{})
            settleEnd=now+std::max<BClock::duration>(now-began,std::chrono::seconds(1));
        return now<settleEnd && (proved || work.load()<pool.nodes_searched()
            || (rootPending && work.load()<blockCap));
    }
    void join(){
        if (timer.joinable()) {
            { std::lock_guard<std::mutex> g(alarmLock); disarmed=true; }
            alarm.notify_one();
            timer.join();
        }
        requestStop();
        if (thread.joinable()) thread.join();
    }
    void start() {
        if (allowed.empty()) {rootPending=false;return;}
        armTimer();
        if (!proofs.empty()) publishProofs();
        if (!parallel) return;
        // [CORALIA 1.0α4] 深さ指定が数ミリ秒で終了しても、専用スレッドの
        // 起動順に左右されないように、根の１手詰の確認だけ先に済ませる。
        if (limits.depth) for (Move m:allowed)
            if (root.gives_check(m)) immediate(root,m);
        // Position and the mutable StateInfo must be private to the proof worker.
        auto base=root.sfen();
        auto* prev=root.state()->previous;
        auto n=root.state()->pliesFromNull;
        auto a=root.state()->continuousCheck[BLACK], b=root.state()->continuousCheck[WHITE];
        workerDone=false;
        thread=std::thread([=] {
            MeterScope metered(quota.limit ? &quota : nullptr,false);
            Position p; StateInfo st{};
            p.set(base,&st);
            st.previous=prev; st.pliesFromNull=n;
            st.continuousCheck[BLACK]=a; st.continuousCheck[WHITE]=b;
            if (!stopped()) run(p);
            rootPending=false;
            workerDone=true;
        });
    }
    // [CORALIA 追加] df-pn の不詰証明、メモリ不足、ノード上限、中断、証明の検証失敗を区別する。
    // 指定手数以内に詰まないと確定できるのは NoMate の場合だけ。
    // A failed attempt is not a negative proof. In particular, df-pn uses
    // Move::null for a disproof and Move::none for an unfinished search.
    enum class Outcome { Found, NoMate, Memory, Nodes, Stopped, Unverified };
    struct Attempt {
        Outcome state;
        Link path{};
    };
    Attempt probe(Position& p,int depth,Move only,u64 cap,bool board=false) {
        if (!board) depth=std::min(depth,drawLimit-p.game_ply()+1);
        if (stopped() || depth<1 || !cap) return {Outcome::Stopped};
        if (limits.nodes) {
            auto used=pool.nodes_searched()+work.load();
            if (used>=limits.nodes) return {Outcome::Stopped};
            cap=std::min<u64>(cap,limits.nodes-used);
        }
        solver.set_max_game_ply(p.game_ply()+depth-1);
        solver.only(only);
        const auto m=solver.mate_dfpn(p,cap);
        if (stopped()) return {Outcome::Stopped};
        if (diagnose) {
            std::lock_guard<std::mutex> lock(io);
            sync_cout << "info string CORALIA proof ply " << p.game_ply()
                      << " bound " << depth << " nodes " << solver.get_nodes_searched()
                      << " move " << USIEngine::move(m) << " root " << USIEngine::move(only)
                      << " result " << (m.is_ok() ? "witness" : m==Move::null() ? "no_mate" :
                            solver.is_out_of_memory() ? "memory" : "nodes") << sync_endl;
        }
        if (m==Move::null()) return {Outcome::NoMate};
        if (!m.is_ok()) return {solver.is_out_of_memory() ? Outcome::Memory : Outcome::Nodes};
        auto tree=solver.solution();
        if (!tree || tree->children.size()!=1) return {Outcome::Unverified};
        Certificate cert{halt,{&halt,blockCap},filter};
        auto r=cert.read(p,tree->children.front());
        if (r && (!only.is_ok() || r->line.front()==only) && int(r->line.size())<=depth)
            return {Outcome::Found,r};
        return {Outcome::Unverified};
    }
    Link solve(Position& p,int depth,Move only,u64 cap) {
        return probe(p,depth,only,cap).path;
    }

    // [CORALIA 追加 0.3.5] 専用スレッドで通常探索の読み筋を王手ごとに検証。
    // 読み筋以外の応手も全て列挙し、各枝を残り手数以内で df-pn に証明させる。
    // １枝でも未確認なら、この試行の全体を捨て、通常の専用探索を継続する。
    Link verifyGuide(Position& p,const Guide& h,size_t at,u64& left,Budget& blocks) {
        const int depth=h.length-int(at);
        if (stopped() || !left || depth<1 || repeat(p)) return {};
        auto check=h.pv[at];
        if (!legal(p,check) || !p.gives_check(check)) return {};
        if (limits.nodes && pool.nodes_searched()+work.load()>=limits.nodes) return {};
        if (ledger && !ledger->acquire(false)) return {};
        --left;
        ++work;
        List replies;
        {
            Step play(p,check);
            if (repeat(p)) return {};
            Path defenses;
            bool interposes=false;
            for (Move m:MoveList<LEGAL_ALL>(p)) {
                defenses.push_back(m);
                interposes|=isBlock(p,m);
            }
            if (!defenses.empty() && depth<3) return {};
            // 同じ局面の全合法応手を証明してから、表示上の無駄合だけを外す。
            for (Move m:defenses) {
                if (!left || stopped()) return {};
                Link answer;
                {
                    Step reply(p,m);
                    if (repeat(p)) return {};
                    if (at+2<h.pv.size() && h.pv[at+1]==m)
                        answer=verifyGuide(p,h,at+2,left,blocks);
                    else {
                        auto start=work.load();
                        answer=solve(p,depth-2,Move::none(),left);
                        left-=std::min<u64>(left,work.load()-start);
                    }
                }
                if (!answer) return {};
                replies.push_back(compose(p,m,{answer},false));
            }
            if (interposes && filter && !blocks.expired()) {
                auto hide=uselessAfterMate(p,blocks);
                replies.erase(std::remove_if(replies.begin(),replies.end(),[&](const Link& r) {
                    return has(hide,r->line.front());
                }),replies.end());
            }
        }
        if (stopped()) return {};
        return compose(p,check,std::move(replies),true);
    }
    Link guided(Position& p,Move evasion,int limit) {
        if (limit<1 || stopped()) return {};
        Guide h=guides.bestFor(evasion,std::min(limit,drawLimit-p.game_ply()+1),allowed);
        if (h.pv.empty()) return {};
        auto& tried=checkedGuides[{evasion.to_u16(),h.pv.front().to_u16()}];
        if (tried.first==h.length && tried.second>=h.pv.size()) return {};
        tried={h.length,h.pv.size()};
        if (diagnose) {
            std::lock_guard<std::mutex> lock(io);
            sync_cout << "info string CORALIA hint probe ply " << p.game_ply()
                      << " bound " << h.length << " move " << USIEngine::move(h.pv.front()) << sync_endl;
        }
        // ヒントが誤っていても、従来の上限までの探索と不詰判定に影響させない。
        u64 left=std::min<u64>(nodeCap,8*u64(h.length+1)*(h.length+1)*(h.length+1));
        Budget blocks{&halt,blockCap};
        Link r=verifyGuide(p,h,0,left,blocks);
        if (r && diagnose) {
            std::lock_guard<std::mutex> lock(io);
            sync_cout << "info string CORALIA hint verified ply " << p.game_ply()
                      << " length " << r->line.size() << sync_endl;
        }
        return r;
    }
    // Only valid for this exact position. Bounds count all actual plies
    // (including interpositions), even when the displayed PV is shorter.
    struct Bounds {
        int disproved=0;
        bool split=false;
        std::vector<int> unfinished;
        std::map<u16,int> refuted;
        bool wasTried(int depth) const {
            return std::find(unfinished.begin(),unfinished.end(),depth)!=unfinished.end();
        }
        bool excludes(Move m,int depth) const {
            const auto i=refuted.find(m.to_u16());
            return depth<=disproved || (i!=refuted.end() && depth<=i->second);
        }
        void remember(int depth, Outcome state) {
            if (state==Outcome::NoMate) disproved=std::max(disproved,depth);
            if (state==Outcome::Memory || state==Outcome::Nodes || state==Outcome::Unverified)
                unfinished.push_back(depth);
        }
    };
    // [CORALIA 追加] 一括探索で決着しなければ初手ごとに分割する。全ての王手を否定できた場合だけ不詰とする。
    // A disjunction over the allowed checks: one checked certificate suffices
    // to improve the PV, but a disproof requires every check to be refuted.
    Attempt shorter(Position& p,int depth,const Path& checks,Bounds& bounds,bool restricted) {
        if (depth<=bounds.disproved) return {Outcome::NoMate};
        // Do not redo a whole-root scout at the very same bound after it
        // exhausted its budget. Split that query into independent arenas.
        if (!restricted && !bounds.split && !bounds.wasTried(depth)) {
            auto all=probe(p,depth,Move::none(),nodeCap);
            if (all.state==Outcome::NoMate || all.state==Outcome::Stopped ||
                (all.path && has(checks,all.path->line.front()))) return all;
        }
        // Check the most forcing moves first. This changes the search order
        // only; merit and display order still operate on proved lines.
        bounds.split=true;
        std::vector<std::pair<size_t,Move>> jobs;
        for (Move m:checks) {
            if (stopped()) return {Outcome::Stopped};
            if (bounds.excludes(m,depth)) continue;
            const bool capture=!p.empty(m.to_sq());
            Step first(p,m);
            jobs.emplace_back(2*MoveList<LEGAL_ALL>(p).size()+!capture,m);
        }
        std::stable_sort(jobs.begin(),jobs.end(),[](const auto& x,const auto& y){
            return x.first<y.first;
        });
        Outcome result=Outcome::NoMate;
        for (auto& job:jobs) {
            auto one=probe(p,depth,job.second,nodeCap);
            if (one.path || one.state==Outcome::Stopped) return one;
            if (one.state==Outcome::NoMate) bounds.refuted[job.second.to_u16()]=depth;
            else result=one.state;
        }
        return {result};
    }
    // [CORALIA 追加] 証明済みの詰みを表示したまま、より短い詰みを探索する。探索上限は無駄合を含む実手数で扱う。
    // The currently proved line remains live throughout a re-search.
    // If several searches discover the same best distance, do this once.
    void minimize(Position& p,const Path& checks,Bounds& bounds,int& attempted) {
        while (!stopped() && !proofs.empty() && proofs.front()->line.size()>=3) {
            const int length=int(proofs.front()->line.size());
            if (length>=attempted) return;
            attempted=length;
            if (auto r=guided(p,Move::none(),length-2)) {
                offer(r);
                continue;
            }
            if (length>7 && !bounds.split && limits.searchmoves.empty()) {
                const int mid=(length*2/3)|1;
                if (mid>bounds.disproved && !bounds.wasTried(mid)) {
                    auto fast=probe(p,mid,Move::none(),std::min<u64>(nodeCap,u64(mid+1)*1536));
                    bounds.remember(mid,fast.state);
                    if (fast.path && has(checks,fast.path->line.front())) {
                        offer(fast.path);
                        continue;
                    }
                }
            }
            const int depth=length-2;
            auto test=shorter(p,depth,checks,bounds,!limits.searchmoves.empty());
            if (test.state==Outcome::Stopped || stopped()) return;
            if (test.path) {
                offer(test.path);
                continue;
            }
            bounds.remember(depth,test.state);
            if (diagnose) {
                std::lock_guard<std::mutex> lock(io);
                sync_cout << "info string CORALIA shorter "
                          << (test.state==Outcome::NoMate ? "ruled_out" : "unresolved")
                          << " bound " << depth << " raw_plies" << sync_endl;
            }
            return;
        }
    }
    static bool better(const Link& x,const Link& y) {
        return !y || (x->line.size()!=y->line.size() ? x->line.size()<y->line.size()
                                                       : Merit::attack(x->cost,y->cost));
    }
    // [CORALIA 追加] 表示時だけ成・不成の重複を省く。どちらを指した場合にも対応できるよう両方の証明を保持する。
    // Called with io held, or before launching the proof worker. The
    // unabridged proofs are retained for searchmoves and for either child.
    void publishProofs() {
        displayed.clear();
        omitted.clear();
        for (const auto& x:proofs) {
            const Move m=x->line.front();
            if (!m.is_promote() && !m.is_drop() &&
                std::any_of(proofs.begin(),proofs.end(),[&](const Link& y) {
                    return sameContinuation(x->line,y->line);
                }))
                omitted.push_back(m);
            else displayed.push_back(x);
        }
        proved=true;
        send();
    }
    // Increase the ordinary search width only if an actual hidden row
    // would leave fewer than N distinct alternatives. No extra time budget.
    bool needReplacement(const Search::RootMoves& roots,size_t done) {
        if (done>=roots.size()) return false;
        std::lock_guard<std::mutex> lock(io);
        if (lateHidden.empty() && (count==1 || (!proved && current.omitted.empty() && defenseReview.hidden.empty()))) return false;
        if (!attack || displayed.size()>=count) return false;
        const auto& skip=proofs.empty() ? current.omitted : omitted;
        if (skip.empty() && lateHidden.empty() && defenseReview.hidden.empty()) return false;
        size_t available=displayed.size();
        for (size_t i=0;i<done && available<count;i++) {
            Move move=roots[i].pv.front();
            if (!has(lateHidden,move) && !has(skip,move) && (proved || !has(defenseReview.hidden,move)) && !child(proofs,move)) ++available;
        }
        return available<count;
    }
    void offer(Link r) {
        if (!r || !has(allowed,r->line.front())) return;
        std::lock_guard<std::mutex> lock(io);
        if (!attack) return;
        auto past=child(proofs,r->line.front());
        if (!better(r,past)) return;
        if (past) std::replace(proofs.begin(),proofs.end(),past,r);
        else proofs.push_back(r);
        order(proofs,true);
        publishProofs();
    }
    Link firstProof(Position& p,int depth,Bounds* bounds=nullptr,Move evasion=Move::none(),bool board=false) {
        // Ask about shorter mates before widening to the configured maximum.
        // A failed scout never limits the following full search.
        // An OR root needs a quick discovery. At an AND root, tightly
        // comparable lengths for each reply are useful from the first pass.
        for (int width=7;width<depth && width<=31;) {
            if (auto r=guided(p,evasion,depth)) return r;
            u64 scout=8*u64(width+1)*(width+1)*(width+1);
            // [CORALIA 1.0α4] movetime の攻めの初回証明に限り、支えのある
            // 王手と駒取りから読む。短縮・玉方・無駄合・go mate には持ち越さない。
            const bool fastAttack=bounds && limits.movetime && !limits.infinite;
            // ７手までの予備探索は movetime に比例させ、長い手順の証明に早く移る。
            // 400ms 以上と完全探索の上限は従来通り。無制限検討には適用しない。
            if (fastAttack && width==7 && limits.movetime<400)
                scout=std::max<u64>(1,scout*limits.movetime/400);
            solver.prefer_supported(fastAttack);
            auto r=probe(p,width,Move::none(),std::min(nodeCap,scout),board);
            solver.prefer_supported(false);
            if (bounds) bounds->remember(width,r.state);
            // 浅い不詰を証明できたときだけ、次の試行を攻守一往復分深くする。
            // 未証明なら従来の刻みで再試行し、どちらも発見後に短縮を行う。
            width=2*width+1+((fastAttack && r.state==Outcome::NoMate) ? 2 : 0);
            if (r.path) {
                if (auto shorter=guided(p,evasion,int(r.path->line.size())-2)) return shorter;
                return r.path;
            }
        }
        if (auto r=guided(p,evasion,depth)) return r;
        auto result=probe(p,depth,Move::none(),nodeCap,board).path;
        if (auto r=guided(p,evasion,result ? int(result->line.size())-2 : depth)) return r;
        return result;
    }
    // [CORALIA 1.0α4] 証明の有無と無駄合の確定を別々に扱う。
    // 未証明の受けを mate と表示しない。除外は柿木判定が成功した手に限る。
    void excludeBlock(Move m, int rootPly) {
        std::lock_guard<std::mutex> lock(io);
        if (!has(allowed,m) || has(lateHidden,m)) return;
        lateHidden.push_back(m);
        allBlocksHidden=lateHidden.size()==allowed.size();
        if (diagnose)
            sync_cout << "info string CORALIA blocks ply " << rootPly
                      << " hidden [" << USIEngine::move(m) << "]" << sync_endl;
        if (!attack && !proofs.empty()) {
            proofs.erase(std::remove_if(proofs.begin(),proofs.end(),
                [&](const Link& r){return r->line.front()==m;}),proofs.end());
            publishProofs();
        } else if (allBlocksHidden || std::any_of(ordinary.begin(),ordinary.end(),
                              [&](const Row& r){return r.move==m;})) send();
    }
    // [CORALIA 1.0β2] 呼び出し元の専用探索でこの王手の詰みが確定したときだけ。
    // 判定器は合駒以外の全応手から基準 N を確定できなければ何も除かない。
    void reviewBlocks(Position& p,List& found) {
        if (pendingBlocks.empty() || stopped() || (limits.nodes && !dynamicRoot)) return;
        Path priority;
        int estimate=0;
        for (const auto& r:found) {
            const auto m=r->line.front();
            if (has(pendingBlocks,m)) priority.push_back(m);
            if (!isBlock(p,m)) estimate=std::max(estimate,int(r->line.size())-1);
        }
        Budget tests=dynamicRoot ? share(false) : Budget{&halt,blockCap};
        if (priority.empty() || tests.expired()) return;
        auto start=BClock::now(); auto cap=tests.left;
        if (diagnose) sync_cout << "info string BLOCKSTART post pending " << priority.size()
                               << " us " << allowedUs(tests,start) << sync_endl;
        Interposition::Proof test(tests,estimate>7 ? &solver : nullptr,estimate,nodeCap,true);
        test.shared(progress,work);
        auto hidden=test.findAfterMate(p,&pendingBlocks,&priority,
            [this,ply=p.game_ply()](Move m){excludeBlock(m,ply);});
        blockLog("post",start,cap,allowedUs(tests,start),test,hidden,pendingBlocks);
        found.erase(std::remove_if(found.begin(),found.end(),[&](const Link& r) {
            return has(lateHidden,r->line.front());
        }),found.end());
    }
    // [CORALIA 1.0β2] 証明木を再生する２関数だけで使用。全応手を照合済みの
    // 子の駒収支に、親の１手だけを加える。初手専用の値は親の手で置き換える。
    // 持駒や盤面が異なる別の枝から評価を借りず、子の順序も compose と同じ。
    static Link replayLine(Position& p,Move m,List replies,bool attacking) {
        if (replies.size()>1) order(replies,!attacking);
        auto result=std::make_shared<Route>();
        auto& pv=result->line;
        auto& cost=result->cost;
        pv.reserve(1+(replies.empty()?0:replies.front()->line.size()));
        pv.push_back(m);
        if (!replies.empty()) {
            const auto& tail=*replies.front();
            pv.insert(pv.end(),tail.line.begin(),tail.line.end());
            cost=tail.cost;
        }
        result->children=std::move(replies);
        cost.destination=int(m.to_sq());
        cost.origin=m.is_drop()?81:int(m.from_sq());
        cost.code=int(m.to_u16());
        const int value=Merit::worth(raw_type_of(p.piece_on(m.to_sq())));
        cost.start=cost.ownStart=0;
        if (attacking) {
            cost.balance+=value;
            if (m.is_drop()) {
                cost.start=Merit::worth(m.move_dropped_piece());
                cost.investment+=cost.start;
                ++cost.units;
            }
        } else {
            cost.balance-=value;
            cost.taken+=value;
            if (m.is_drop()) {
                cost.ownStart=Merit::worth(m.move_dropped_piece());
                cost.ownInvestment+=cost.ownStart;
                ++cost.ownUnits;
            }
        }
        return result;
    }
    // [CORALIA 1.0β2] 同じ王手への逃げ・取りについて既に得た証明木を利用する。
    // 合駒を取った後も同じ手順が成立するか、現局面で全応手を再生する。
    // 新しい受け、非合法手、千日手、手数超過があれば既存の探索に任せる。
    // ここでは合駒を一切省略しない。取った駒の使用可否もまだ判定しない。
    Link replay(Position& p,const List& tree,Square from,Square to,int left,Budget& b) {
        if (left<1 || b.stop() || repeat(p)) return {};
        if (!ledger) ++work;
        auto m=tree.front()->line.front();
        if (!m.is_drop() && m.from_sq()==from) {
            if (to==m.to_sq() || p.empty(to) || color_of(p.piece_on(to))!=p.side_to_move()) return {};
            m=p.to_move(m.is_promote() ? make_move_promote16(to,m.to_sq()) : make_move16(to,m.to_sq()));
            from=SQ_NONE;
        }
        if (!legal(p,m) || !p.gives_check(m)) return {};
        List replies;
        {
            Step check(p,m);
            if (repeat(p)) return {};
            for (auto a:MoveList<LEGAL_ALL>(p)) {
                auto r=child(tree.front()->children,a);
                if (!r || r->children.empty()) return {};
                Link next;
                { Step evasion(p,a); next=replay(p,r->children,from,to,left-2,b); }
                if (!next) return {};
                replies.push_back(replayLine(p,a,{next},false));
            }
        }
        return replayLine(p,m,std::move(replies),true);
    }
    // 持駒の違う同型局面には手順だけを貸す。盤面・持駒に照らして
    // 全応手を再生できた場合だけ採用する。異なる go には持ち越さない。
    std::map<Key, List> continuationsByBoard;
    Link reuseCapture(Position& p,Move block,const List& ordinaryProofs,Square original,
                      Square current,int left,Budget& b) {
        if (left<1 || b.stop() || repeat(p)) return {};
        if (!ledger) ++work;
        // 王手駒を移すだけで済む場合に限って証明木を再利用する。
        for (auto m:MoveList<CHECKS_ALL>(p)) {
            if (m.is_drop() || m.to_sq()!=block.to_sq() || !p.legal(m)
                || (current!=SQ_NONE && m.from_sq()!=current)) continue;
            List replies;
            bool complete=true;
            {
                Step check(p,m);
                if (repeat(p)) continue;
                for (auto a:MoveList<LEGAL_ALL>(p)) {
                    if (b.expired()) return {};
                    Link next;
                    auto r=child(ordinaryProofs,a);
                    auto sq=original==SQ_NONE ? m.from_sq() : original;
                    if (r && !r->children.empty()) {
                        Step evasion(p,a);
                        next=replay(p,r->children,sq,m.to_sq(),left-2,b);
                        // 王手駒の位置で短い枝の詰め方が変わる場合だけ、
                        // 既存の探索で同じ長さまで読む。元の証明を流用しない。
                        const int n=int(r->children.front()->line.size());
                        if (!next && n<=3 && n<=left-2 && !b.expired() && !repeat(p)) {
                            auto& prior=continuationsByBoard[Key(p.state()->board_key)];
                            if (!prior.empty()) next=replay(p,prior,SQ_NONE,SQ_NONE,n,b);
                            if (!next && !b.expired()) {
                                auto start=work.load();
                                next=probe(p,n,Move::none(),std::min<u64>(b.left,128),true).path;
                                b.left-=std::min(b.left,work.load()-start);
                                if (next) prior={next};
                            }
                        }
                    } else if (isBlock(p,a)) {
                        Step evasion(p,a);
                        next=reuseCapture(p,a,ordinaryProofs,sq,m.to_sq(),left-2,b);
                    }
                    if (!next) {complete=false;break;}
                    replies.push_back(replayLine(p,a,{next},false));
                }
            }
            if (complete) return replayLine(p,m,std::move(replies),true);
        }
        return {};
    }
    // [CORALIA 追加] 玉方では対象の全応手に詰みの証明がそろってから公表する。
    void defend(Position& p) {
        List found,ordinaryProofs;
        Path replies=allowed;
        const bool classify=!pendingBlocks.empty() && !repeat(p);
        if (classify) {
            for (Move m:MoveList<LEGAL_ALL>(p))
                if (!has(replies,m)) replies.push_back(m);
            std::stable_partition(replies.begin(),replies.end(),[&](Move m){return !isBlock(p,m);});
        }
        bool complete=classify;
        Budget reuse{&halt,blockCap,rootEnd};
        for (auto m:replies) {
            if (stopped()) return;
            Link r=child(proofs,m);
            const bool listed=has(allowed,m);
            const bool block=classify && isBlock(p,m);
            if (!r) {
                Link answer;
                { Step after(p,m);
                  if (block && !ordinaryProofs.empty() && !reuse.expired())
                      answer=reuseCapture(p,m,ordinaryProofs,SQ_NONE,SQ_NONE,maximum-1,reuse);
                  if (!answer && !repeat(p)) answer=firstProof(p,maximum-1,nullptr,m,classify); }
                if (!answer) {
                    if (classify && complete && diagnose)
                        sync_cout << "info string CORALIA root mate unconfirmed" << sync_endl;
                    if (listed || limits.searchmoves.empty()) return;
                    complete=false;
                    continue;
                }
                r=compose(p,m,{answer},false);
            }
            if (classify && !block) ordinaryProofs.push_back(r);
            if (listed) found.push_back(r);
        }
        if (complete && diagnose)
            sync_cout << "info string CORALIA root mate verified" << sync_endl;
        auto publish=[&] {
            std::lock_guard<std::mutex> lock(io);
            proofs=found;
            order(proofs,false);
            // 未判定の有効合を恣意的に降格させない。無駄合が確定した時点で
            // その応手を取り除き、残った手を同じ基準で再度順位付けする。
            attack=false;
            allBlocksHidden=proofs.empty();
            publishProofs();
        };
        // [CORALIA 追加 0.3.5] 先に読んだ応手についても、他の応手の読了を
        // 待つ間に通常探索から短い筋が届いていれば、最長の枝から先に検証する。
        order(found,false);
        for (auto& r:found) {
            auto m=r->line.front();
            Link answer;
            { Step after(p,m); answer=guided(p,m,int(r->line.size())-3); }
            if (answer) r=compose(p,m,{answer},false);
        }
        if (complete && !stopped()) {
            order(found,false);
            reviewBlocks(p,found);
        }
        // [CORALIA 1.0β2] 短縮・無駄合の除外を済ませた全対象手で判定する。
        // 表示順位の外や判定保留の応手でも、１つでも上限を超えれば公表しない。
        const int remaining=drawLimit-p.game_ply()+1;
        if (found.empty() || std::any_of(found.begin(),found.end(),[&](const Link& r) {
            return int(r->line.size())>remaining;
        })) { rootPending=false; return; }
        publish();
        rootPending=false;
        // Give every long defense a quick chance to shorten before doing
        // an expensive disproof. Publish each verified reduction.
        for (auto& r:found) {
            Move m=r->line.front();
            int limit=int(r->line.size())-3;
            while (limit>=1 && !stopped()) {
                Link answer;
                { Step after(p,m);
                  const auto scout=std::min<u64>(nodeCap,u64(limit+1)*1536);
                  answer=guided(p,m,limit);
                  if (!answer) answer=solve(p,limit,Move::none(),scout); }
                if (!answer) break;
                r=compose(p,m,{answer},false);
                publish();
                limit=int(r->line.size())-3;
            }
        }
        // Shorten each attacking continuation before comparing defense lengths.
        for (auto& r:found) {
            auto m=r->line.front();
            int bound=int(r->line.size())-3;
            Bounds local;
            Path replies;
            while (bound>0 && !stopped()) {
                Link answer;
                {Step after(p,m);
                 if (replies.empty())
                     for (Move check:MoveList<LEGAL_ALL>(p))
                         if (p.gives_check(check)) replies.push_back(check);
                 answer=guided(p,m,bound);
                 if (!answer) answer=shorter(p,bound,replies,local,false).path;}
                if (!answer) break;
                r=compose(p,m,{answer},false);
                publish();
                bound=int(r->line.size())-3;
            }
        }
        for (auto& r:found) {
            if (stopped()) return;
            auto m=r->line.front();
            auto continuation=r->children.front();
            Link improved;
            { Step after(p,m);
              Budget budget{&halt,nodeCap},blocks{&halt,blockCap};
              improved=Refinement::Search(budget,blocks,filter).bestAttack(p,int(continuation->line.size())); }
            if (improved && improved->line.size()<=continuation->line.size()) {
                r=compose(p,m,{improved},false);
                publish();
            }
        }
    }
    // [CORALIA 追加] 攻め方はまず詰みを見つけて手数の短縮を試み、続いて他の王手も初手に指定して調べる。
    void immediate(Position& p,Move m,bool directOnly=false) {
        if (attack && maximum>=1 && p.game_ply()<=drawLimit) {
            bool mate=false;
            {
                Step test(p,m);
                if (repeat(p)) return;
                const MoveList<LEGAL_ALL> replies(p);
                mate=!replies.size();
                // [CORALIA 1.0β2] １手詰の検査で、合駒だけが続く詰み上がりも扱う。
                if (!directOnly && !mate && filter && std::all_of(replies.begin(),replies.end(),
                        [&](Move a){return isBlock(p,a);})) {
                    Budget b{&halt,blockCap,rootEnd};
                    Interposition::Proof end(b,nullptr,0,0,true);
                    Interposition::RootProgress local;
                    end.shared(local,work);
                    mate=end.terminal(p,replies);
                }
            }
            if (mate) offer(compose(p,m,{},true));
        }
    }
    void run(Position& p) {
        Path checks;
        for (Move m:allowed) if (!has(lateHidden,m) && p.gives_check(m)) {
            checks.push_back(m);
            if (!limits.depth) immediate(p,m);
        }
        if (stopped() || (checks.empty() && !p.in_check())) return;
        solver.count_in(&work);
        solver.alloc(hash);
        if (!attack) {defend(p);return;}
        Bounds bounds;
        int attempted=MAX_PLY+1;
        if (proofs.empty() && limits.searchmoves.empty() && !checks.empty())
            offer(firstProof(p,maximum,&bounds));
        if (proofs.empty() && p.in_check()) {
            defend(p);
            // 証明できなかった場合も、時計使用時の早期終了抑止はここまで。
            if (limits.use_time_management()) rootPending=false;
            if (!attack || allBlocksHidden) return;
        }
        // [CORALIA 1.0α2] df-pn の「実手数以内に詰まない」は、無駄合を除く
        // 比較の下限に使えない。短い実手数での探索は発見を早めるためだけに使う。
        // 表示枠が何行埋まっているかによらず、同じ王手を同じ順序で比較する。
        minimize(p,checks,bounds,attempted);
        std::map<u16,int> compared;

        for (u64 batch=std::min<u64>(nodeCap,2048); !stopped(); batch=std::min(nodeCap,batch*8)) {
            // [CORALIA 1.0α2] 初手固定で有効な全応手を検証。最短と同じ手数も
            // 対象に含める。直接の１手詰と、無駄合を除けば１手詰の手も比較する。
            if (!proofs.empty()) for (Move m:checks) {
                if (stopped()) return;
                // 深い詰みでも、まず短い手順の比較を一巡させる。
                const int distance=std::min<int>(proofs.front()->line.size(),
                    batch==nodeCap ? maximum : batch<=2048 ? 5 : batch<=16384 ? 7 : maximum);
                auto it=compared.find(m.to_u16());
                if (it!=compared.end() && it->second>=distance) continue;
                Budget budget{&halt,batch}, blocks{&halt,blockCap};
                Refinement::Search compare(budget,blocks,filter,true);
                auto candidate=compare.solve(p,m,distance);
                if (stopped()) return;
                const bool complete=compare.complete() && !budget.expired() && !blocks.expired();
                const Link past=child(proofs,m);
                if (candidate && better(candidate,past)) {
                    // 初めて採用する王手にも、設定された実手数上限の範囲での
                    // 連続王手の証明を求める。未完了なら次の周回で再試行する。
                    if (!past && !solve(p,maximum,m,batch)) continue;
                    offer(candidate);
                } else if (candidate && complete && past && candidate->line.size()==past->line.size()
                           && candidate->line!=past->line) {
                    // 以前の暫定手順よりも玉方の損が少ない場合にも、確定した手順を使う。
                    std::lock_guard<std::mutex> lock(io);
                    std::replace(proofs.begin(),proofs.end(),past,candidate);
                    order(proofs,true);
                    publishProofs();
                }
                if (complete) compared[m.to_u16()]=distance;
            }
            // [CORALIA 1.0α2] 別の詰みの発見には設定された実手数上限を使う。
            // 比較済みの手でも、別の手順でより短い詰みを発見したら保持する。
            for (Move m:checks) {
                if (stopped()) return;
                auto past=child(proofs,m);
                if (!past && !bounds.excludes(m,maximum)) {
                    auto probeResult=probe(p,maximum,m,batch);
                    if (probeResult.state==Outcome::NoMate)
                        bounds.refuted[m.to_u16()]=maximum;
                    if (probeResult.path) {
                        offer(probeResult.path);
                        minimize(p,checks,bounds,attempted);
                    }
                    past=child(proofs,m);
                }
                while (past && !stopped()) {
                    // 表示手数より短い実手数なら必ず改善する。失敗しても上の
                    // 無駄合を除く比較を打ち切らず、実手数の試行だけを省く。
                    int scout=int(past->line.size())-2;
                    if (scout<3 || bounds.excludes(m,scout)) break;
                    auto x=probe(p,scout,m,batch);
                    if (x.state==Outcome::NoMate) bounds.refuted[m.to_u16()]=scout;
                    if (!x.path) break;
                    offer(x.path);
                    minimize(p,checks,bounds,attempted);
                    past=child(proofs,m);
                }
            }
            if (batch>=nodeCap) break;
        }
        // 第２候補以降も各初手の最短手数と駒の使い方を比較する。
        List todo=proofs;
        for (const auto& route:todo) {
            if (stopped()) return;
            Budget budget{&halt,nodeCap}, blocks{&halt,blockCap};
            auto improved=Refinement::Search(budget,blocks,filter,true).solve(
                p,route->line.front(),int(route->line.size()));
            if (improved && improved->line.size()<=route->line.size()) {
                // 各応手で短縮した結果を反映する。玉方が別の応手を選び直す場合もある。
                std::lock_guard<std::mutex> lock(io);
                std::replace(proofs.begin(),proofs.end(),route,improved);
                order(proofs,true);
                publishProofs();
            }
        }
    }
    // [CORALIA 追加] 証明済みの連続王手を mate で先に出す。攻め方で MultiPV に空きがあれば通常探索の候補を補う。
    void send() {
        // 深さ指定の初回検査中に無駄合を先に出さない。中断・未確認の場合は
        // 保留していた通常の候補を finish で返す。無制限検討では保留しない。
        if (limits.depth && rootPending && !proved && !stopped()) {
            deferredRows=true;
            return;
        }
        deferredRows=false;
        size_t index=0;
        auto emit=[&](Score score,const std::string& text,int depth,int sel,const std::string& bound) {
            Search::InfoFull info{};
            info.multiPV=++index;
            info.score=score; info.pv=text;
            info.depth=std::max(1,depth); info.selDepth=std::max(info.depth,sel);
            info.nodes=nodes+work.load(); info.hashfull=hashfull;
            info.timeMs=std::max<usize>(1,std::chrono::duration_cast<std::chrono::milliseconds>(
                Budget::Clock::now()-began).count());
            info.nps=info.nodes*1000/info.timeMs;
            info.bound=bound;
            mgr.updates.onUpdateFull(info);
        };
        if (allBlocksHidden) {
            if (sentResign || (limits.depth && !limits.searchmoves.empty() && !lateHidden.empty())) return;
            sentResign=true;
            // [CORALIA 1.0α7] 初回・検討途中とも、無駄合だけが残る局面は cp と投了を通知。
            emit(Score::from_internal_value(USIEngine::to_cp(VALUE_MIN_EVAL)),"resign",1,1,"");
            return;
        }
        // [CORALIA 追加] 必至の投了は詰み上がりと区別する。既定は cp。
        // MultiPV の第１枠を投了に使い、残る枠に実際の合法手を出す。
        if (proofs.empty() && !alternatives.empty()) {
            auto score=[&](Value v) {
                return show ? Score(v) : Score::from_internal_value(USIEngine::to_cp(v));
            };
            const auto& best=alternatives.front();
            emit(score(best.value),"resign",best.depth,best.sel,"");
            for (const auto& r:alternatives) {
                if (index>=count) break;
                emit(score(r.value),r.pv,r.depth,r.sel,"");
            }
            return;
        }
        for (auto& x:displayed) {
            auto d=int(x->line.size());
            emit(Score(attack?mate_in(d):mated_in(d)),notation(x->line),d,d,"");
            if (index>=count) return;
        }
        if (!attack) return;
        if (!proofs.empty()) std::stable_sort(ordinary.begin(),ordinary.end(),
            [](const Row& a,const Row& b){return a.value>b.value;});
        Path seen;
        for (auto& r:ordinary) {
            if (has(lateHidden,r.move) || child(proofs,r.move) || has(seen,r.move) || !has(allowed,r.move)) continue;
            seen.push_back(r.move);
            Score score(r.value);
            // [CORALIA 追加] 既定では、通常探索だけが返した mate は必至を含むため cp で出す。show が有効なら元の mate 表示を残す。
            if (!show && is_mate_or_mated(r.value))
                score=Score::from_internal_value(USIEngine::to_cp(r.value));
            emit(score,r.pv,r.depth,r.sel,r.bound);
            if (index>=count) return;
        }
    }
    // [CORALIA 追加] 同じ局面・同じ上限で同じ検証を深さごとに繰り返さない。
    int lastDefenseBound=0;
    // [CORALIA 追加] 並行探索を切り、必至を cp で示す設定のとき、Rijin の mate を連続王手で再検証する。
    // With parallel search disabled, only verify a continuous mate once
    // the ordinary search itself has reported a mating score.
    void verifyReported(const Rows& fresh) {
        if (parallel || show || fresh.empty() || pool.stop) return;
        Budget b=clockBudget(), tests=clockBudget();
        tests.left=nodeCap;
        if (root.in_check() && is_mated(fresh.front().value) && !proved) {
            // [CORALIA 変更] MultiPV は出力件数。第 1 候補の mate は検証の契機と手数の
            // 目安にだけ使う。表示外を含む全応手に対し、その後の連続王手を個別に証明する。
            // 未証明や中断が一つでもあれば部分結果を採用せず、通常の評価値表示を保つ。
            if (!fresh.front().bound.empty()) return;
            int cap=std::min({maximum-1,VALUE_MATE+fresh.front().value-1,drawLimit-root.game_ply()});
            if (cap<1 || cap==lastDefenseBound || tests.expired()) return;
            lastDefenseBound=cap;
            List all;
            Refinement::Search search(tests,b,filter);
            for (auto m:allowed) {
                Link link;
                {
                    Step reply(root,m);
                    link=search.bestAttack(root,cap);
                }
                if (!link) return;
                all.push_back(compose(root,m,{link},false));
            }
            if (!all.empty()) {
                proofs=std::move(all);
                order(proofs,false); attack=false; publishProofs();
            }
        } else if (attack) {
            for (auto& r:fresh) {
                if (!is_mate(r.value) || !r.bound.empty() || !root.gives_check(r.move)) continue;
                int bound=std::min({maximum,VALUE_MATE-r.value,drawLimit-root.game_ply()+1});
                auto& old=tried[r.move.to_u16()];
                if (old && old<=bound) continue;
                old=bound;
                if (tests.expired()) return;
                offer(refine(root,r.move,bound,tests,b,filter));
            }
        }
    }
    void update(Rows fresh,usize searched,int fullness) {
        // [CORALIA 追加 0.3.5] 通常探索の PV は詰みの検証に向けた手掛かりに限る。
        if (parallel && !halt)
            for (const auto& r:fresh)
                if (r.bound.empty()) guides.learn(root,r.value,r.pv,maximum);
        verifyReported(fresh);
        // [CORALIA 追加 0.3.5] 全応手の証明に先立ち、初回の表示用に１手詰の
        // 受けを比較する。残りが少ないときも完了済みの同じ手順だけを使う。
        if (ranking && !show && !proved && !current.rows.empty() && alternatives.empty()) {
            const auto& first=current.rows.front();
            if (is_mate_or_mated(first.value) && first.pv.size()>2) {
                Budget quick=clockBudget(), blocks=clockBudget();
                const auto used=searched+work.load();
                auto available=std::min<u64>(searched,nodeCap);
                if (limits.nodes) available=std::min<u64>(available,used<limits.nodes?limits.nodes-used:0);
                quick.left=available;
                continuations.select(root,first,maximum,drawLimit,quick,blocks,filter,true);
                if (!ledger) work+=available-quick.left;
            }
        }
        auto verified=proveResignation(searched);
        {
            std::lock_guard<std::mutex> lock(io);
            if (!verified.empty() && proofs.empty()) alternatives=std::move(verified);
            if (!alternatives.empty() && proofs.empty()) {
                nodes=searched; hashfull=fullness;
                send();
                return;
            }
        }
        Budget b=clockBudget();
        if (!current.rows.empty() && !proved) {
            Rows ordered;
            // [CORALIA 追加 0.3.5] 通常探索の確定した候補を初手のまま保ち、
            // 途中局面の受け・攻めも同じ規則で比較する。時間制限と停止を共有する。
            Budget pvWork=clockBudget();
            const auto used=searched+work.load();
            // 通常探索で既に読んだ規模まで。USI の上限も超えない。
            u64 available=std::min<u64>(nodeCap,searched);
            if (limits.nodes) available=std::min<u64>(available,used<limits.nodes?limits.nodes-used:0);
            pvWork.left=available;
            const bool quietLoss=current.loss() && !root.in_check();
            // [CORALIA 1.0α6] 専用探索の結果はそのまま使う。通常探索の必至では、
            // 途中から短くなった手順も初手の直後から検証して順位・着手へ反映する。
            Decision revised;
            const int cap=std::min({maximum,int(MAX_PLY)-1,drawLimit-root.game_ply()+1});
            for (const auto& x:current.rows) {
                Path line=ranking && !show ? continuations.select(root,x,maximum,drawLimit,pvWork,b,filter)
                                           : x.pv;
                if (quietLoss)
                    defenseReview.observe(root,x,line,continuations.replyProof(x.pv.front()),
                                          cap,pvWork,filter,diagnose);
                revised.candidates.push_back(x);
                revised.candidates.back().pv=std::move(line);
            }
            if (quietLoss) defenseReview.apply(root,revised,current,cap,pvWork,filter,diagnose);
            // [CORALIA 1.0α6] 読み筋を更新した後にも同一手順をまとめる。
            // 次点の補充と最終着手は同じ順位を参照し、通常探索から不成を戻さない。
            defenseReview.deduplicate(root,revised.candidates);
            for (const auto& x:revised.candidates) {
                if (has(defenseReview.hidden,x.pv.front())) continue;
                if (ordered.empty()) { decision=x.pv; decisionScore=x.value; }
                ordered.push_back({x.pv.front(),x.value,notation(x.pv),x.depth,int(x.pv.size()),""});
                if (ordered.size()>=count) break;
            }
            if (!ledger) work+=available-pvWork.left;
            for (auto& r:fresh) if (!has(current.omitted,r.move) && !has(defenseReview.hidden,r.move))
                ordered.push_back(r);
            fresh.swap(ordered);
        } else { decision.clear(); defenseReview.hidden.clear(); }
        // [CORALIA 1.0β2] 通常探索の読み筋はそのまま。連続王手の証明が
        // そろった手順だけを別途、証明木で無駄合判定したうえで表示する。
        std::lock_guard<std::mutex> lock(io);
        ordinary=std::move(fresh);
        nodes=searched;hashfull=fullness;
        send();
    }
    // [CORALIA 追加] 終了時に詰みの証明があればその第 1 候補を着手に使う。なければ通常探索に基づく専用順位を用い、
    // どちらもなければ false を返して Rijin の着手選択に戻す。
    bool workersFinalized=false,deferredRows=false;
    bool finish(const Search::RootMoves& moves, bool hidePonder=false) {
        // [CORALIA α6] 補助側の順位を引き取って再入する場合も証明木は一度だけ保存。
        if (!workersFinalized) {
            workersFinalized=true;
            join();
            // [CORALIA 1.0β2] 時間制御時、通常探索の１手詰で専用側より先に終了した場合。
            // 評価値だけでは確定せず、王手後に合法応手がゼロの候補のみ採る。
            // 停止後に合駒の再帰検査や df-pn は始めない。
            if (limits.use_time_management() && attack && proofs.empty()
                && !moves.empty() && moves.front().score==mate_in(1)) {
                for (Move m:allowed)
                    if (!has(lateHidden,m) && root.gives_check(m)) immediate(root,m,true);
            }
            if (diagnose) sync_cout << "info string BLOCKEND ordinary " << pool.nodes_searched()
                        << " work " << work.load() << sync_endl;
            // [CORALIA 1.0α2] 全候補の無駄合が後から確定した場合も、予備判定で
            // 全候補を除外したときと同じく、架空の詰み手数を付けずに投了する。
            if (allBlocksHidden) { mgr.updates.onBestmove("resign",""); return true; }
            if (parallel && limits.searchmoves.empty()) guides.save(root,filter,maximum,drawLimit);
        }
        if (proofs.empty() && current.rows.empty() && alternatives.empty() && lateHidden.empty()) {
            if (deferredRows) send();
            return false;
        }
        // [CORALIA 変更] 停止直前に判明した成・不成の重複も、確定済みの次点から補う。
        while (needReplacement(moves,ordinaryCount)) ++ordinaryCount;
        Rows latest;
        for (auto& r:moves) {
            if (!r.pv.empty() && has(lateHidden,r.pv.front())) continue;
            bool old=r.score==-VALUE_INFINITE;
            auto v=old?r.previousScore:r.uciScore;
            if (old && !r.previousScoreExact) continue;
            const auto& pv=old ? r.previous_or_current_pv() : r.pv;
            if (pv.empty() || !pv.front().is_ok() || v==-VALUE_INFINITE) continue;
            latest.push_back({pv.front(),v,notation(pv),int(pv.size()),old ? r.previousSelDepth : r.selDepth,""});
            if (latest.size()>=ordinaryCount) break;
        }
        if (!latest.empty() || proofs.empty()) update(std::move(latest),pool.nodes_searched(),hashfull);
        else send();
        if (!proofs.empty()) {
            auto best=displayed.front();
            decision=best->line;
            // [CORALIA 追加] 検討で第 2 候補以降を選ぶ場合や 2 手進める場合に備え、各初手とその応手の先の証明木を保存する。
            // Any displayed candidate can be played on a GUI, including PV2.
            // [CORALIA 1.0β2] 詰み上がりでは有効な応手が０手でも証明済み。
            // 同じ棋譜で１手進んだときに、合駒だけを再び候補に戻さない。
            for (auto& route:proofs) if (!route->children.empty() || attack) {
                Step first(root,route->line.front());
                saved.push_back({Record(root,filter,maximum,drawLimit),route->children,!attack});
                for (auto& reply:route->children) if (!reply->children.empty() || !attack) {
                    Step second(root,reply->line.front());
                    saved.push_back({Record(root,filter,maximum,drawLimit),reply->children,attack});
                }
            }
        }
        // [CORALIA 追加] 確定した投了を通常探索の暫定着手で上書きしない。
        if (proofs.empty() && !alternatives.empty()) {
            mgr.bestPreviousScore=mgr.bestPreviousAverageScore=alternatives.front().value;
            mgr.updates.onBestmove("resign","");
            return true;
        }
        // [CORALIA 1.0α4] stop が詰み証明より早いときも、確定除外した合駒を
        // Rijin の先頭手から復活させない。表示と同じ順で未除外の初手を使う。
        if (proofs.empty() && !lateHidden.empty()) {
            for (const auto& r:ordinary) if (!has(lateHidden,r.move) && has(allowed,r.move)) {
                decision={r.move}; decisionScore=r.value;
                break;
            }
            if (decision.empty() || has(lateHidden,decision.front())) {
                // [CORALIA 1.0α6] 通常探索の初回完了前にノードを使い切った場合。
                // 確定除外を守った既存の予備着手を、bestmove の直前にも１行示す。
                // 評価未確定時は本体の output_pv と同じ VALUE_ZERO。深さ０で区別する。
                auto fallback=[&](Move m) {
                    const auto text=USIEngine::move(m);
                    Search::InfoFull info{};
                    info.multiPV=1;
                    info.score=Score(VALUE_ZERO);
                    info.pv=text;
                    info.depth=info.selDepth=0;
                    info.nodes=pool.nodes_searched()+work.load();
                    info.hashfull=hashfull;
                    info.timeMs=std::max<usize>(1,std::chrono::duration_cast<std::chrono::milliseconds>(
                        Budget::Clock::now()-began).count());
                    info.nps=info.nodes*1000/info.timeMs;
                    mgr.updates.onUpdateFull(info);
                    mgr.updates.onBestmove(text,"");
                    return true;
                };
                for (const auto& r:moves) if (!r.pv.empty() && !has(lateHidden,r.pv.front())
                                             && has(allowed,r.pv.front()))
                    return fallback(r.pv.front());
                for (Move m:allowed) if (!has(lateHidden,m)) return fallback(m);
            }
        }
        if (decision.empty()) return false;
        auto score=proofs.empty() ? decisionScore :
            (attack ? mate_in(int(decision.size())) : mated_in(int(decision.size())));
        mgr.bestPreviousScore=score;
        mgr.bestPreviousAverageScore=score;
        if (USIEngine::to_cp(score)<=-resign) {
            mgr.updates.onBestmove("resign","");
            return true;
        }
        std::string ponder;
        if (!hidePonder && decision.size()>1 && (!proofs.empty() || !filter)) ponder=USIEngine::move(decision[1]);
        mgr.updates.onBestmove(USIEngine::move(decision.front()),ponder);
        return true;
    }
};
} // namespace YaneuraOu::Island
