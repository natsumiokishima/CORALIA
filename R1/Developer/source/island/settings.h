// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstdlib>
namespace YaneuraOu::Island {
// [CORALIA 変更] 1.0α2 の既定値を一括使用。USI には CORALIA_AddOn だけを登録。
// これらは通常の go と並行する詰み探索用。go mate はメモリ量だけを共用する。
inline constexpr int MaxPly = 63;
inline constexpr int HashMB = 64;
inline constexpr int MaxNodes = 2000000;
inline constexpr int BlockCap = 100000;
// 診断ログのみ。指し手選択を変える設定は環境変数にも作らない。
inline bool traceEnabled() {
    const char* p = std::getenv("CORALIA_TRACE");
    return p && p[0]=='1' && !p[1];
}
}
