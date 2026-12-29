// SPDX-License-Identifier: GPL-3.0
#pragma once
#include "settings.h"
#include "lines.h"
#include <atomic>
#include <chrono>
#include <thread>

namespace YaneuraOu::Island {

// [CORALIA 追加] go mate は攻め方の連続王手だけを探索する。通常検討の並行探索の
// オン・オフや手数・ノードの上限、定跡、入玉宣言、候補手の順位に依存しない。
inline std::string goMate(Position& root, const Search::LimitsType& limits,
                          const OptionsMap&, ThreadPool& pool) {
    auto expired = [&] {
        return pool.stop.load(std::memory_order_relaxed) ||
               (limits.mate != INT32_MAX && now() - limits.startTime >= limits.mate);
    };
    if (expired()) return "timeout";

    Mate::Dfpn::MateDfpnSolver solver{Mate::Dfpn::DfpnSolverType::Node32bit};
    solver.alloc(HashMB);
    solver.set_max_game_ply(0);
    std::atomic<bool> cancel{false}, done{false};
    std::string answer = "timeout";

    // [CORALIA 追加] USI の受信スレッドは stop を処理し続ける。探索中と証明木の
    // 再生中は、同じ期限・同じ停止指示で双方を打ち切る。中断は不詰にしない。
    std::thread watch([&] {
        while (!done.load(std::memory_order_relaxed)) {
            if (expired()) {
                cancel = true;
                solver.dfpn_stop(true);
                return;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    });

    const auto m = solver.mate_dfpn(root, 0);
    if (!expired()) {
        if (m == Move::null()) answer = "nomate";
        else if (m.is_ok()) {
            const auto tree = solver.solution();
            if (tree && tree->children.size() == 1) {
                // [CORALIA 追加] 全応手の合法性を検証し、GUI が最後の合駒まで
                // 実際に再生できる詰み手順を返す。通常検討の無駄合省略は適用しない。
                Certificate cert{cancel, {&cancel, 0}, false};
                auto proof = cert.read(root, tree->children.front());
                if (proof && !proof->line.empty() && proof->line.front() == m)
                    answer = notation(proof->line);
            }
        }
    }
    if (expired()) answer = "timeout";
    done = true;
    watch.join();
    return answer;
}
} // namespace YaneuraOu::Island
