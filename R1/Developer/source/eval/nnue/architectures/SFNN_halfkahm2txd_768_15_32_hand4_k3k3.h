// SFNN without PSQT architecture

#ifndef CLASSIC_NNUE_SFNN_SFNN_HALFKAHM2TXD_768_15_32_HAND4_K3K3_H_INCLUDED
#define CLASSIC_NNUE_SFNN_SFNN_HALFKAHM2TXD_768_15_32_HAND4_K3K3_H_INCLUDED

#include "../features/feature_set.h"

#include "../features/half_ka_hm2.h"

#include "sfnn_network.h"

namespace YaneuraOu {
namespace Eval::NNUE {

// Input features used in evaluation function
// 評価関数で用いる入力特徴量

    using RawFeatures = Features::FeatureSet<
        Features::HalfKA_hm2<Features::Side::kFriend>>;

    // [BulletOu] 利きの組 (Threat) の入力。FT の重みは RawFeatures の行の後ろに kThreatDimensions 行が続き、
    // 別の累積値 (AccumulatorState::threat_acc) で差分計算して、FT の出力の直前に足す。
    #define NNUE_THREAT_FEATURES 1
    #define NNUE_THREAT_PROFILE 10
    #define NNUE_THREAT_DEFENDED 1
    
    constexpr IndexType kThreatDimensions = 192640;

    // Number of input feature dimensions after conversion
    // 変換後の入力特徴量の次元数
    constexpr IndexType kTransformedFeatureDimensions = 768;

    // 小幅SFNN専用。従来幅のSFNNでは定義せず、既存の高速経路をそのまま使う。
    

    // Number of networks stored in the evaluation file
    constexpr int LayerStacks = 36;

    #define NNUE_SFNN_HAND_BUCKETS 4
    #define NNUE_SFNN_HAND_BUCKET_TYPE 1
    #define NNUE_SFNN_KING_BUCKETS 9
    #define NNUE_SFNN_KING_BUCKET_TYPE 1
    #define NNUE_SFNN_PROGRESS_BUCKETS 1

    // Number of groups for the first affine layer of SFNN.
    // common+shard fc_0でのみ2以上になる。
    constexpr IndexType kHidden1GroupCount = 1;

    // common+shard fc_0 settings. kHidden1ShardDimensions is per shard.
    constexpr bool kHidden1UsesCommonShard = false;
    constexpr IndexType kHidden1CommonDimensions = 0;
    constexpr IndexType kHidden1ShardDimensions = 0;

    // 各層の次元数
    constexpr IndexType kInputDims   = kTransformedFeatureDimensions;
    constexpr IndexType kHidden1Dims = 15;
    constexpr bool kUseShortcut = true;
    constexpr IndexType kHidden1OutputDims = kHidden1Dims + (kUseShortcut ? 1 : 0);
    constexpr IndexType kHidden2Dims = 32;                              

    #if !defined(ENABLE_SFNN_16BIT_WEIGHT)
    
    #if defined(NNUE_SFNN_FUSED_FT)
    #define NNUE_HAS_SFNN_ACCUMULATOR_PROPAGATE
    #define NNUE_HAS_SFNN16_ACCUMULATOR_PROPAGATE
    #endif
    
    #endif

    using Fc0Layer = Layers::AffineTransformSparseInputExplicit<kInputDims, kHidden1OutputDims>;
    #if defined(ENABLE_SFNN_16BIT_WEIGHT)
    using NetworkBase = SfnnNetwork16<kInputDims, kHidden1Dims, kHidden2Dims, kUseShortcut>;
    #else
    using NetworkBase = SfnnNetwork<Fc0Layer, kInputDims, kHidden1Dims, kHidden2Dims, kUseShortcut>;
    #endif

    struct Network : NetworkBase {
        static std::string GetStructureString() {
            return "SFNN_HALFKAHM2TXD_768_15_32_HAND4_K3K3";
        }
    };

}  // namespace Eval::NNUE
}  // namespace YaneuraOu

#endif // CLASSIC_NNUE_SFNN_HALFKAHM2TXD_768_15_32_HAND4_K3K3_H_INCLUDED
