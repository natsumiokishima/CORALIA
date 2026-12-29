// NNUE評価関数の差分計算用のクラス

#ifndef CLASSIC_NNUE_ACCUMULATOR_H_INCLUDED
#define CLASSIC_NNUE_ACCUMULATOR_H_INCLUDED

#include "../../config.h"

#if (defined(EVAL_NNUE) || defined(EVAL_SFNN))

#include "../../types.h"
#include "../../misc.h"
#include "nnue_architecture.h"
#include "../../evaluate.h"

#include <array>
#include <cassert>

namespace YaneuraOu {
namespace Eval::NNUE {

// 入力特徴量をアフィン変換した結果を保持するクラス
// 従来NNUEでは最終評価値も保持する。SFNNでは手番に依存しないFT累積値だけを保持する。
// AVX-512命令を使用する場合に64bytesのアライメントが要求される。
struct alignas(64) Accumulator {
  i16
      accumulation[2][kRefreshTriggers.size()][kTransformedFeatureDimensions];
  bool computed_accumulation = false;
#if defined(EVAL_NNUE)
  Value score = VALUE_ZERO;
  bool computed_score = false;
#endif
};

#if defined(EVAL_SFNN)
// Changes are written directly into the next accumulator frame.
// 着手の差分は、次の累積値フレームへ直接書き込む。
#if defined(NNUE_THREAT_FEATURES) && defined(NNUE_THREAT_INCR)
// [BulletOu] 1 手で変わった利きの組 (生の鍵、bit31 が 1 なら増えた組、0 なら消えた組)。do_move で作る。
// 入り切らなかったときは n = kOverflow にして、使う側は足し直す。
struct ThreatDirtyList {
    static constexpr u16 kCapacity = 256;
    static constexpr u16 kOverflow = 0xFFFF;
    u16 n = 0;
    u32 v[kCapacity];
};
#endif

struct Dirties {
    Eval::DirtyPiece dirtyPiece;
#if defined(NNUE_THREAT_FEATURES) && defined(NNUE_THREAT_INCR)
    ThreatDirtyList dirtyThreats;
#endif
};

struct AccumulatorState: public Accumulator, Dirties {
    AccumulatorState* previous = nullptr;
#if defined(NNUE_THREAT_FEATURES) && !defined(NNUE_THREAT_REFRESH) && !defined(NNUE_THREAT_INCR)
    // [BulletOu] 利きの組 (Threat) の累積値 (バイアスなし、FT の出力の直前に accumulation に足す) と、
    // その局面の利きの組の生の鍵 (昇順)。差分は計算済みの祖先の鍵の列との差で求める。
    alignas(64) i16 threat_acc[2][kTransformedFeatureDimensions];
    u32 threat_keys[384];
    u16 threat_num = 0;
    bool threat_computed = false;
    bool threat_mirror[2] = {false, false};
#endif
};

class AccumulatorStack {
   public:
    static constexpr usize MaxSize = MAX_PLY + 1;

    AccumulatorStack() noexcept { reset(); }
    const AccumulatorState& latest() const noexcept { return accumulators[size - 1]; }
    AccumulatorState& latest() noexcept { return accumulators[size - 1]; }

    void reset() noexcept {
        size = 1;
        auto& st = latest();
        st.computed_accumulation = false;
        st.previous = nullptr;
        st.dirtyPiece.dirty_num = 0;
#if defined(NNUE_THREAT_FEATURES) && !defined(NNUE_THREAT_REFRESH) && !defined(NNUE_THREAT_INCR)
        st.threat_computed = false;
#endif
    }

    Dirties& push([[maybe_unused]] const Position& pos) noexcept {
        assert(size < MaxSize);
        auto* previous = &latest();
        auto& st = accumulators[size++];
        st.computed_accumulation = false;
        st.previous = previous;
        st.dirtyPiece.dirty_num = 0;
#if defined(NNUE_THREAT_FEATURES) && !defined(NNUE_THREAT_REFRESH) && !defined(NNUE_THREAT_INCR)
        st.threat_computed = false;
#endif
#if defined(NNUE_THREAT_FEATURES) && defined(NNUE_THREAT_INCR)
        st.dirtyThreats.n = 0;
#endif
        return st;
    }

    void pop() noexcept {
        assert(size > 1);
        --size;
    }

   private:
    std::array<AccumulatorState, MaxSize> accumulators;
    usize size = 1;
};
#else
using AccumulatorState = StateInfo;
#endif

} // namespace Eval::NNUE
} // namespace YaneuraOu

#endif  // (defined(EVAL_NNUE) || defined(EVAL_SFNN))

#endif
