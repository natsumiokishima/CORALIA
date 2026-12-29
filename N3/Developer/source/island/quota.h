// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <atomic>
#include <chrono>
#include <thread>
#include "../types.h"

namespace YaneuraOu::Island {
// CORALIA 1.0α3 Linux 試験。１回の go nodes に含まれる通常探索、証明、
// 読み筋の検査が共通の一枠を使う。実行したあとでカウンタを丸めない。
struct Quota {
    u64 limit=0, normalLimit=0;
    std::atomic<u64> used{0}, ordinaryClaimed{0};
    std::atomic<bool>* pending=nullptr;
    std::atomic<bool>* cancelled=nullptr;
    std::atomic<u64>* auxiliary=nullptr;
    bool exhausted() const { return used.load(std::memory_order_relaxed)>=limit; }
    static bool debit(std::atomic<u64>& a, u64 max) {
        auto n=a.load(std::memory_order_relaxed);
        while (n<max)
            if (a.compare_exchange_weak(n,n+1,std::memory_order_relaxed)) return true;
        return false;
    }
    // 合駒の確認待ちに限り、通常探索側（PV検査を含む）は先に一部だけ使う。
    // 残りは全応手の証明と再検査を優先する。失敗・中断時も未使用分を返す。
    bool acquire(bool ordinary, bool canWait=false) {
        if (ordinary && pending->load() && !debit(ordinaryClaimed,normalLimit)) {
            if (!canWait) return false;
            while (pending->load()) {
                if (cancelled->load() || exhausted()) return false;
                std::this_thread::sleep_for(std::chrono::microseconds(100));
            }
        }
        return !cancelled->load(std::memory_order_relaxed) && debit(used,limit);
    }
};
inline thread_local Quota* ledger=nullptr;
inline thread_local bool ordinarySide=false;
struct MeterScope {
    Quota* saved=ledger;
    bool side=ordinarySide;
    MeterScope(Quota* q,bool normal) { ledger=q; ordinarySide=normal; }
    ~MeterScope() { ledger=saved; ordinarySide=side; }
};
inline bool chargeAux() {
    if (!ledger) return true;
    if (!ledger->acquire(ordinarySide)) return false;
    ledger->auxiliary->fetch_add(1,std::memory_order_relaxed);
    return true;
}
}
