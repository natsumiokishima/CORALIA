// A class that converts the input features of the NNUE evaluation function
// NNUE評価関数の入力特徴量の変換を行うクラス

#ifndef CLASSIC_NNUE_FEATURE_TRANSFORMER_H_INCLUDED
#define CLASSIC_NNUE_FEATURE_TRANSFORMER_H_INCLUDED

#include "../../config.h"
#include "../../extra/tools.h"

#if (defined(EVAL_NNUE) || defined(EVAL_SFNN))

#if defined(EVAL_SFNN)
#define USE_ELEMENT_WISE_MULTIPLY
#endif

#include "../../types.h"
#include "../../memory.h"
#include "nnue_common.h"
#include "nnue_architecture.h"
#include "nnue_accumulator.h"
#include "features/index_list.h"
#if defined(NNUE_THREAT_FEATURES)
#include "features/threat_hm2.h"
#endif
#if !defined(NNUE_THREAT_WIDTH)
#define NNUE_THREAT_WIDTH kHalfDimensions
#endif
#if defined(NNUE_THREAT_DEFENDED) && !defined(NNUE_THREAT_REFRESH)
#error "NNUE_THREAT_DEFENDED (halfkahm2txd) needs NNUE_THREAT_REFRESH (the incremental paths use raw keys without the defended bit)"
#endif
#if defined(NNUE_THREAT_KINGZONE) && !defined(NNUE_THREAT_REFRESH)
#error "NNUE_THREAT_KINGZONE (halfkahm2txk / txdk) needs NNUE_THREAT_REFRESH (the incremental paths use raw keys without the king-zone features)"
#endif
#if defined(THREAT_TIMING) || defined(THREAT_DIRECT_TIMING)
#include <x86intrin.h>
#endif

#if defined(USE_LAZY_EVALUATE) && USE_LAZY_EVALUATE > 1
#include "features/half_ka_hm2.h"
#endif

#include <algorithm>  // std::clamp
#include <array>
#include <cstring>  // std::memset()
#include <cstdio>

// Lossless packed FT weights; keep unsupported builds on the original path.
#if defined(NNUE_FT_SPARSE8) && defined(USE_AVX512) && defined(EVAL_SFNN)
#define NNUE_FT_PACKED8
#if defined(NNUE_THREAT_FEATURES)
#error "NNUE_FT_PACKED8 (sparse8) does not support NNUE_THREAT_FEATURES"
#endif
#include <limits>
#include <vector>
#endif

#if defined(USE_FINNY_TABLES)
#include <cstdint>
#include <memory>
#endif

namespace YaneuraOu {
namespace Eval::NNUE {

inline AccumulatorState* resolve_state([[maybe_unused]] const Position& pos,
                                       AccumulatorState* state) {
#if defined(EVAL_NNUE)
    return state ? state : pos.state();
#else
    assert(state);
    return state;
#endif
}

inline Accumulator& accumulator_of(AccumulatorState* state) {
#if defined(EVAL_SFNN)
    return *state;
#else
    return state->accumulator;
#endif
}
inline const Accumulator& accumulator_of(const AccumulatorState* state) {
#if defined(EVAL_SFNN)
    return *state;
#else
    return state->accumulator;
#endif
}
inline void invalidate_score([[maybe_unused]] Accumulator& accumulator) {
#if defined(EVAL_NNUE)
    accumulator.computed_score = false;
#endif
}

// If vector instructions are enabled, we update and refresh the
// accumulator tile by tile such that each tile fits in the CPU's
// vector registers.
// ベクトル命令が有効な場合、変数のタイルを、
// 各タイルがCPUのベクトルレジスタに収まるように、更新してリフレッシュする。
#define VECTOR

#if defined(USE_AVX512)
using vec_t = __m512i;
#define vec_load(a) _mm512_load_si512(a)
#define vec_store(a, b) _mm512_store_si512(a, b)
#define vec_add_16(a, b) _mm512_add_epi16(a, b)
#define vec_sub_16(a, b) _mm512_sub_epi16(a, b)
#define vec_mulhi_16(a, b) _mm512_mulhi_epi16(a, b)
#define vec_set_16(a) _mm512_set1_epi16(a)
#define vec_max_16(a, b) _mm512_max_epi16(a, b)
#define vec_min_16(a, b) _mm512_min_epi16(a, b)
#define vec_slli_16(a, b) _mm512_slli_epi16(a, b)
#define vec_packus_16(a, b) _mm512_packus_epi16(a, b)
#define vec_zero() _mm512_setzero_si512()
#if defined(NNUE_FT_REGS)
static_assert(NNUE_FT_REGS >= 1 && NNUE_FT_REGS <= 24, "NNUE_FT_REGS must be in [1, 24]");
static constexpr IndexType kNumRegs = NNUE_FT_REGS;
#else
static constexpr IndexType kNumRegs = 24;
#endif

#elif defined(USE_AVX2)
using vec_t = __m256i;
#define vec_load(a) _mm256_load_si256(a)
#define vec_store(a, b) _mm256_store_si256(a, b)
#define vec_add_16(a, b) _mm256_add_epi16(a, b)
#define vec_sub_16(a, b) _mm256_sub_epi16(a, b)
#define vec_mulhi_16(a, b) _mm256_mulhi_epi16(a, b)
#define vec_set_16(a) _mm256_set1_epi16(a)
#define vec_max_16(a, b) _mm256_max_epi16(a, b)
#define vec_min_16(a, b) _mm256_min_epi16(a, b)
#define vec_slli_16(a, b) _mm256_slli_epi16(a, b)
#define vec_packus_16(a, b) _mm256_packus_epi16(a, b)
#define vec_zero() _mm256_setzero_si256()
static constexpr IndexType kNumRegs = 16;

#elif defined(USE_SSE2)
using vec_t = __m128i;
#define vec_load(a) (*(a))
#define vec_store(a, b) *(a) = (b)
#define vec_add_16(a, b) _mm_add_epi16(a, b)
#define vec_sub_16(a, b) _mm_sub_epi16(a, b)
#define vec_mulhi_16(a, b) _mm_mulhi_epi16(a, b)
#define vec_set_16(a) _mm_set1_epi16(a)
#define vec_max_16(a, b) _mm_max_epi16(a, b)
#define vec_min_16(a, b) _mm_min_epi16(a, b)
#define vec_slli_16(a, b) _mm_slli_epi16(a, b)
#define vec_packus_16(a, b) _mm_packus_epi16(a, b)
#define vec_zero() _mm_setzero_si128()
static constexpr IndexType kNumRegs = Is64Bit ? 16 : 8;

#elif defined(USE_MMX)
using vec_t = __m64;
#define vec_load(a) (*(a))
#define vec_store(a, b) *(a) = (b)
#define vec_add_16(a, b) _mm_add_pi16(a, b)
#define vec_sub_16(a, b) _mm_sub_pi16(a, b)
#define vec_zero() _mm_setzero_si64()
static constexpr IndexType kNumRegs = 8;

#elif defined(USE_NEON)
using vec_t = int16x8_t;
#define vec_load(a) (*(a))
#define vec_store(a, b) *(a) = (b)
#define vec_add_16(a, b) vaddq_s16(a, b)
#define vec_sub_16(a, b) vsubq_s16(a, b)
#define vec_mulhi_16(a, b) vqdmulhq_s16(a, b)
#define vec_set_16(a) vdupq_n_s16(a)
#define vec_max_16(a, b) vmaxq_s16(a, b)
#define vec_min_16(a, b) vminq_s16(a, b)
#define vec_slli_16(a, b) vshlq_s16(a, vec_set_16(b))
#define vec_packus_16(a, b) reinterpret_cast<vec_t>(vcombine_u8(vqmovun_s16(a), vqmovun_s16(b)))
#define vec_zero() \
	vec_t { 0 }
static constexpr IndexType kNumRegs = 16;

#else
#undef VECTOR

#endif

/*
 例) SFNN1536のときのkNumChunksの計算

┌─────────┬───────────────┬─────────────────┬────────────┐
│  SIMD            │ sizeof(vec_t)                │ / sizeof(int16)                  │ kNumChunks             │
├─────────┼───────────────┼─────────────────┼────────────┤
│ AVX-512          │ 64                           │ 32                               │ 1536/32=48             │
├─────────┼───────────────┼─────────────────┼────────────┤
│ AVX2             │ 32                           │ 16                               │ 1536/16=96             │
├─────────┼───────────────┼─────────────────┼────────────┤
│ SSE2             │ 16                           │ 8                                │ 1536/8=192             │
├─────────┼───────────────┼─────────────────┼────────────┤
│ NEON             │ 16                           │ 8                                │ 1536/8=192             │
└─────────┴───────────────┴─────────────────┴────────────┘
*/

constexpr IndexType MaxChunkSize = 16;

// Input feature converter
// 入力特徴量変換器
class FeatureTransformer {
   private:
	// Number of output dimensions for one side
	// 片側分の出力の次元数
	static constexpr IndexType kHalfDimensions = kTransformedFeatureDimensions;

#if defined(VECTOR)
	//static constexpr IndexType kTileHeight = kNumRegs * sizeof(vec_t) / 2;
	//static_assert(kHalfDimensions % kTileHeight == 0, "kTileHeight must divide kHalfDimensions");
	// ⇨  AVX-512でこの制約守れないっぽ。
#endif

   public:
	// Output type
	// 出力の型
	using OutputType = TransformedFeatureType;
	using BiasType   = i16;
	using WeightType = i16;

	// Number of input/output dimensions
	// 入出力の次元数
	static constexpr IndexType kInputDimensions  = RawFeatures::kDimensions;
#if defined(NNUE_THREAT_FEATURES)
	// [BulletOu] FT の重みの行数 = RawFeatures の行 + 利きの組 (Threat) の行
	static_assert(kThreatDimensions == Features::ThreatHm2::kDimensions);
	static constexpr usize kWeightRows = usize(kInputDimensions) + kThreatDimensions;
#else
	static constexpr usize kWeightRows = kInputDimensions;
#endif
#if defined(USE_ELEMENT_WISE_MULTIPLY)
	static constexpr IndexType kOutputDimensions = kHalfDimensions;
#else
	static constexpr IndexType kOutputDimensions = kHalfDimensions * 2;
#endif

	// Size of forward propagation buffer
	// 順伝播用バッファのサイズ
	static constexpr usize kBufferSize = kOutputDimensions * sizeof(OutputType);

	// Hash value embedded in the evaluation file
	// 評価関数ファイルに埋め込むハッシュ値
	static constexpr u32 GetHashValue() {
#if defined(EVAL_SFNN)
		// 学習部と整合性とるの面倒なのでSFNNのときはこれに固定しておく。
		return 0x5f134ab8u;
#else
		return RawFeatures::kHashValue ^ kOutputDimensions;
#endif
	}

	// A string that represents the structure
	// 構造を表す文字列
	static std::string GetStructureString() {
		return RawFeatures::GetName() + "[" + std::to_string(kInputDimensions) + "->"
		       + std::to_string(kHalfDimensions) + "x2]";
	}

	// Read network parameters
	// パラメータを読み込む
	Tools::Result ReadParameters(std::istream& stream) {
#if defined(USE_ELEMENT_WISE_MULTIPLY)
#if defined(NNUE_FT_PACKED8)
		sparse8_enabled_ = false;
#endif
		read_leb_128<BiasType>(stream, biases_, kHalfDimensions);
		read_leb_128<WeightType>(stream, weights_, kHalfDimensions * kWeightRows);
#if defined(NNUE_THREAT_FEATURES)
		{
			static u32 threat_gen_counter = 0;
			threat_generation_ = ++threat_gen_counter;
		}
		// [BulletOu] 利きの組の表は関数内の static で、-fno-threadsafe-statics のため初回の構築がスレッド間で競合する
		// (16 スレッドの探索の始めに評価値が狂うのを 11-29 に照合で確認)。読み込み時 (単一スレッド) に作っておく。
		(void)Features::ThreatHm2::tables();
		(void)Features::ThreatHm2::fast_tables();
#endif

#if defined(VECTOR) && !defined(NNUE_SMALL_SFNN_FT)
		permute_weights(inverse_order_packs);
#endif
		scale_weights(true);
#if defined(NNUE_FT_PACKED8)
		if (!stream.fail())
			prepare_sparse8_weights();
#endif
#if defined(NNUE_THREAT_FEATURES)
		threat8_ = false;
#if defined(NNUE_THREAT_INT8) && defined(USE_AVX2)
		if (!stream.fail()) {
			threat8_ = pack_threat8();
			if (!threat8_)
				sync_cout << "info string Threat weights do not fit int8; using int16 rows" << sync_endl;
#if defined(NNUE_THREAT_PAIR8)
			build_threat8c();
#endif
		}
#endif
#endif

#if defined(USE_FINNY_TABLES)
		if (!stream.fail())
			++finny_generation_;
#endif
#else
		for (usize i = 0; i < kHalfDimensions; ++i) biases_[i] = read_little_endian<BiasType>(stream);
		for (usize i = 0; i < kHalfDimensions * kInputDimensions; ++i)
			weights_[i] = read_little_endian<WeightType>(stream);
#if defined(USE_FINNY_TABLES)
		if (!stream.fail())
			++finny_generation_;
#endif
#endif
		return !stream.fail() ? Tools::ResultCode::Ok : Tools::ResultCode::FileReadError;
	}

	// Write network parameters
	// パラメータを書き込む
	bool WriteParameters(std::ostream& stream) const {
		stream.write(reinterpret_cast<const char*>(biases_), kHalfDimensions * sizeof(BiasType));
#if defined(NNUE_FT_PACKED8)
		if (sparse8_enabled_) {
			// Preserve the existing writer's int16 layout, including permutation/scaling.
			alignas(kCacheLineSize) WeightType column[kHalfDimensions];
			const auto* packed = reinterpret_cast<const i8*>(weights_);
			for (IndexType i = 0; i < kInputDimensions; ++i) {
				for (IndexType j = 0; j < kHalfDimensions; ++j)
					column[j] = int(packed[i * kHalfDimensions + j]) * 2;
				apply_sparse8_corrections(column, i, 1);
				stream.write(reinterpret_cast<const char*>(column), sizeof(column));
			}
		} else
#endif
#if defined(NNUE_THREAT_FEATURES)
		if (threat8_) {
#if defined(NNUE_THREAT_PAIR8)
			if (threat8c_) return false;  // 詰めた行は元の形に戻せない (書き出しは PAIR8 なしのビルドで)
#endif
			stream.write(reinterpret_cast<const char*>(weights_), usize(kHalfDimensions) * kInputDimensions * sizeof(WeightType));
			std::vector<WeightType> row(kHalfDimensions);
			for (u32 r = 0; r < kThreatDimensions; ++r) {
				const i8* w8 = threat_row8(r);
				for (IndexType j = 0; j < kHalfDimensions; ++j) row[j] = WeightType(int(w8[j]) * 2);
				stream.write(reinterpret_cast<const char*>(row.data()), kHalfDimensions * sizeof(WeightType));
			}
			return !stream.fail();
		}
#endif
		stream.write(reinterpret_cast<const char*>(weights_), kHalfDimensions * kWeightRows * sizeof(WeightType));
		return !stream.fail();
	}

	// Proceed with the difference calculation if possible
	// 可能なら差分計算を進める
	bool UpdateAccumulatorIfPossible(const Position& pos, AccumulatorState* state) const {
        state = resolve_state(pos, state);
		const auto now = state;
		if (accumulator_of(now).computed_accumulation) {
			return true;
		}
		const auto prev = now->previous;
#if defined(NNUE_THREAT_FEATURES) && defined(NNUE_THREAT_INCR)
		if (threat_overflow(now)) return false;
#endif
		if (prev && accumulator_of(prev).computed_accumulation) {
#if defined(NNUE_FT_PACKED8)
			if (sparse8_enabled_) update_accumulator<true>(pos, state);
			else
#endif
				update_accumulator<false>(pos, state);
			return true;
		}
#if defined(USE_LAZY_EVALUATE) && USE_LAZY_EVALUATE > 1
        if constexpr (kUseMultiPly) {
#if defined(NNUE_FT_PACKED8)
            if (sparse8_enabled_) return update_from_computed_ancestor<true>(pos, state);
#endif
            return update_from_computed_ancestor<false>(pos, state);
        }
#endif
        return false;
    }

#if defined(USE_LAZY_EVALUATE) && USE_LAZY_EVALUATE > 1
    // Merge changes directly from a computed ancestor, skipping intermediate FT states.
    // 計算済み祖先からの変化をまとめ、中間局面のFT計算を省略する。
    template<bool Packed>
    bool update_from_computed_ancestor(const Position& pos, AccumulatorState* state) const {
        state = resolve_state(pos, state);
        const auto* ancestor = state;
        std::array<BonaPiece, PIECE_NUMBER_NB> old_pieces[2];
        std::array<bool, PIECE_NUMBER_NB> changed{};
        const BonaPiece* current_pieces[2] = {
          pos.eval_list()->piece_list_fb(), pos.eval_list()->piece_list_fw()};
        for (int c = 0; c < COLOR_NB; ++c)
            std::copy_n(current_pieces[c], PIECE_NUMBER_NB, old_pieces[c].begin());

        // Count state links; SFNN stores no additional state for null moves.
        // 前状態へのリンク数で数える。SFNNではnull move用の状態を積まない。
        int distance = 0;
#if defined(NNUE_THREAT_FEATURES) && defined(NNUE_THREAT_INCR)
        const ThreatDirtyList* tdirty[USE_LAZY_EVALUATE + 1];
#endif
        while (ancestor && !accumulator_of(ancestor).computed_accumulation
               && distance < USE_LAZY_EVALUATE) {
            if (!ancestor->previous)
                return false;
#if defined(NNUE_THREAT_FEATURES) && defined(NNUE_THREAT_INCR)
            if (threat_overflow(ancestor)) return false;
            tdirty[distance] = &ancestor->dirtyThreats;
#endif
            const auto& dirty = ancestor->dirtyPiece;
            for (int n = 0; n < dirty.dirty_num; ++n) {
                const auto piece = dirty.pieceNo[n];
                // King moves change feature coordinates; fall back to the ordinary refresh.
                // 玉の移動で特徴量の座標系が変わる場合は、従来のrefresh経路へ戻す。
                if (piece >= PIECE_NUMBER_KING)
                    return false;
                changed[piece] = true;
                for (int c = 0; c < COLOR_NB; ++c)
                    old_pieces[c][piece] = dirty.changed_piece[n].old_piece.from[c];
            }
            ++distance;
            ancestor = ancestor->previous;
        }
        if (!ancestor || !accumulator_of(ancestor).computed_accumulation
            || distance > USE_LAZY_EVALUATE)
            return false;

        auto& accumulator = accumulator_of(state);
        for (int c = 0; c < COLOR_NB; ++c) {
            const auto king_piece = current_pieces[c][PIECE_NUMBER_KING + c];
            const Square king = static_cast<Square>((king_piece - f_king) % SQ_NB);
            Features::IndexList removed, added;
            for (int piece = 0; piece < PIECE_NUMBER_NB; ++piece) {
                if (!changed[piece] || old_pieces[c][piece] == current_pieces[c][piece])
                    continue;
                removed.push_back(Features::HalfKA_hm2<Features::Side::kFriend>::MakeIndex(
                  king, old_pieces[c][piece]));
                added.push_back(Features::HalfKA_hm2<Features::Side::kFriend>::MakeIndex(
                  king, current_pieces[c][piece]));
            }
#if defined(NNUE_THREAT_FEATURES) && defined(NNUE_THREAT_INCR)
            ThreatIndexList tremoved, tadded;
            for (int d = 0; d < distance; ++d)
                append_threat_changes(pos, Color(c), *tdirty[d], tremoved, tadded);
#endif
#if defined(VECTOR)
            update_accumulator_tiled<Packed>(accumulator_of(ancestor).accumulation[c][0],
              accumulator.accumulation[c][0], [&](vec_t* acc, IndexType offset) {
                  for (auto index : removed) sub_weight_from_tile<Packed>(acc, index, offset);
                  for (auto index : added) add_weight_to_tile<Packed>(acc, index, offset);
#if defined(NNUE_THREAT_FEATURES) && defined(NNUE_THREAT_INCR)
                  for (auto index : tremoved) sub_weight_from_tile<Packed>(acc, index, offset);
                  for (auto index : tadded) add_weight_to_tile<Packed>(acc, index, offset);
#endif
              });
#else
            auto* destination = accumulator.accumulation[c][0];
            std::copy_n(accumulator_of(ancestor).accumulation[c][0], kHalfDimensions, destination);
            for (auto index : removed)
                for (IndexType j = 0; j < kHalfDimensions; ++j)
                    destination[j] -= weights_[kHalfDimensions * index + j];
            for (auto index : added)
                for (IndexType j = 0; j < kHalfDimensions; ++j)
                    destination[j] += weights_[kHalfDimensions * index + j];
#endif
        }
        accumulator.computed_accumulation = true;
        invalidate_score(accumulator);
        return true;
    }
#endif

#if defined(EVAL_SFNN) && defined(USE_LAZY_EVALUATE) && USE_LAZY_EVALUATE > 1
    // A refreshed child can also supply uncomputed parent accumulators.
    // 全計算した子局面から逆向きに差分更新し、未計算の親局面も準備する。
    template<bool Packed>
    void backward_update_incremental(const Position& pos, AccumulatorState* state) const {
        int distance = 0;
        while (state->previous && !state->previous->computed_accumulation) {
            auto* parent = state->previous;
            ++distance;
            if (distance > USE_LAZY_EVALUATE)
                break;
            const auto& dirty = state->dirtyPiece;
            bool kingMoved = false;
            for (int n = 0; n < dirty.dirty_num; ++n)
                kingMoved |= dirty.pieceNo[n] >= PIECE_NUMBER_KING;
            if (kingMoved)
                break;
#if defined(NNUE_THREAT_FEATURES) && defined(NNUE_THREAT_INCR)
            if (threat_overflow(state))
                break;
#endif

            // Until a king moves, all these states use the current feature coordinates.
            // 玉が動く手の直前まで、各フレームは現在と同じ特徴量の座標系を使える。
            Features::IndexList removed[2], added[2];
            bool reset[2]{};
            RawFeatures::AppendChangedIndices(pos, kRefreshTriggers[0], removed, added,
                                              reset, dirty);
            for (const Color perspective : COLOR) {
                assert(!reset[perspective]);
                const auto* source = state->accumulation[perspective][0];
                auto* target = parent->accumulation[perspective][0];
#if defined(NNUE_THREAT_FEATURES) && defined(NNUE_THREAT_INCR)
                ThreatIndexList tremoved, tadded;
                append_threat_changes(pos, perspective, state->dirtyThreats, tremoved, tadded, true);
#endif
#if defined(VECTOR)
                update_accumulator_tiled<Packed>(source, target, [&](vec_t* acc, IndexType offset) {
                    for (auto index : added[perspective]) sub_weight_from_tile<Packed>(acc, index, offset);
                    for (auto index : removed[perspective]) add_weight_to_tile<Packed>(acc, index, offset);
#if defined(NNUE_THREAT_FEATURES) && defined(NNUE_THREAT_INCR)
                    for (auto index : tremoved) sub_weight_from_tile<Packed>(acc, index, offset);
                    for (auto index : tadded) add_weight_to_tile<Packed>(acc, index, offset);
#endif
                });
#else
                std::copy_n(source, kHalfDimensions, target);
                for (auto index : added[perspective])
                    for (IndexType j = 0; j < kHalfDimensions; ++j)
                        target[j] -= weights_[kHalfDimensions * index + j];
                for (auto index : removed[perspective])
                    for (IndexType j = 0; j < kHalfDimensions; ++j)
                        target[j] += weights_[kHalfDimensions * index + j];
#endif
            }
            parent->computed_accumulation = true;
            state = parent;
        }
    }
#endif

#if defined(NNUE_THREAT_FEATURES) && defined(NNUE_THREAT_INCR)
    // [BulletOu] 利きの組を HalfKA と同じ累積値で差分計算する (Stockfish の Threat Inputs と同じ形)。
    // 差分は do_move が作る (Dirties::dirtyThreats)。行の番号は kInputDimensions + Threat の index。
    using ThreatIndexList = Features::ValueList<IndexType, 1280>;
    static bool threat_overflow(const AccumulatorState* s) { return s->dirtyThreats.n == ThreatDirtyList::kOverflow; }
    static void append_threat_changes(const Position& pos, Color c, const ThreatDirtyList& d,
                                      ThreatIndexList& removed, ThreatIndexList& added, bool reverse = false) {
        using T = Features::ThreatHm2;
        const bool mir = T::mirror_of(pos, c);
        for (int k = 0; k < d.n; ++k) {
            const u32 v = d.v[k];
#if defined(THREAT_PROF_SMALLTABLE)
            const IndexType idx = kInputDimensions + T::index_of(v, c, mir) % THREAT_PROF_SMALLTABLE;
#else
            const IndexType idx = kInputDimensions + T::index_of(v, c, mir);
#endif
            if (((v >> 31) != 0) != reverse) added.push_back(idx);
            else removed.push_back(idx);
        }
    }
    static void append_threat_active(const Position& pos, Color c, ThreatIndexList& active) {
        using T = Features::ThreatHm2;
        u32 keys[T::kMaxKeys];
        const int n = T::collect_keys(pos, keys);
        const bool mir = T::mirror_of(pos, c);
#if defined(THREAT_PROF_SMALLTABLE)
        for (int k = 0; k < n; ++k) active.push_back(kInputDimensions + T::index_of(keys[k], c, mir) % THREAT_PROF_SMALLTABLE);
#else
        for (int k = 0; k < n; ++k) active.push_back(kInputDimensions + T::index_of(keys[k], c, mir));
#endif
    }
    void add_threat_rows(BiasType* acc, const ThreatIndexList& list) const {
        if (list.size() == 0) return;
#if defined(VECTOR)
        update_accumulator_tiled<false>(acc, acc, [&](vec_t* a, IndexType offset) {
            for (auto index : list) add_weight_to_tile<false>(a, index, offset);
        });
#else
        for (auto index : list)
            for (IndexType j = 0; j < kHalfDimensions; ++j) acc[j] += weights_[usize(kHalfDimensions) * index + j];
#endif
    }
#endif

    void EnsureAccumulator(const Position& pos, bool refresh, AccumulatorState* state) const {
        state = resolve_state(pos, state);
#if defined(THREAT_TIMING)
		static thread_local u64 et[6] = {};
		const bool was = accumulator_of(state).computed_accumulation;
		const bool prevc = state->previous && accumulator_of(state->previous).computed_accumulation;
		const u64 e0 = __rdtsc();
		bool ok = !refresh && UpdateAccumulatorIfPossible(pos, state);
		const u64 e1 = __rdtsc();
		if (!was) { if (ok) { if (prevc) { et[0] += e1 - e0; ++et[3]; } else { et[1] += e1 - e0; ++et[4]; } } }
		if (!ok) {
#if defined(NNUE_FT_PACKED8)
			if (sparse8_enabled_) refresh_accumulator<true>(pos, state); else
#endif
			refresh_accumulator<false>(pos, state);
			if constexpr (kUseMultiPly) backward_update_incremental<false>(pos, state);
			et[2] += __rdtsc() - e1; ++et[5];
		}
		static thread_local u64 ecnt = 0;
		if ((++ecnt & ((1 << 21) - 1)) == 0)
			std::fprintf(stderr, "ensure calls %llu | 1ply n %llu cyc %.0f | multi n %llu cyc %.0f | refresh n %llu cyc %.0f\n",
			             (unsigned long long)ecnt, (unsigned long long)et[3], double(et[0]) / std::max<u64>(1, et[3]),
			             (unsigned long long)et[4], double(et[1]) / std::max<u64>(1, et[4]),
			             (unsigned long long)et[5], double(et[2]) / std::max<u64>(1, et[5]));
		return;
#endif
		if (refresh || !UpdateAccumulatorIfPossible(pos, state)) {
#if defined(NNUE_FT_PACKED8)
			if (sparse8_enabled_) refresh_accumulator<true>(pos, state);
			else
#endif
				refresh_accumulator<false>(pos, state);
#if defined(EVAL_SFNN) && defined(USE_LAZY_EVALUATE) && USE_LAZY_EVALUATE > 1
            if constexpr (kUseMultiPly) {
#if defined(NNUE_FT_PACKED8)
                if (sparse8_enabled_) backward_update_incremental<true>(pos, state);
                else
#endif
                    backward_update_incremental<false>(pos, state);
            }
#endif
		}
	}

#if defined(ENABLE_TEST_CMD)
	// Independent reference for checking both incremental updates and Finny.
	// Deliberately bypass all cached accumulators.
	void RefreshAccumulatorForTest(const Position& pos, AccumulatorState* state) const {
        state = resolve_state(pos, state);
		auto& accumulator = accumulator_of(state);
		for (IndexType i = 0; i < kRefreshTriggers.size(); ++i) {
			Features::IndexList active_indices[2];
			RawFeatures::AppendActiveIndices(pos, kRefreshTriggers[i], active_indices);
			for (const auto perspective : COLOR) {
#if defined(NNUE_FT_PACKED8)
				if (sparse8_enabled_) refresh_accumulator_from_scratch<true>(
					accumulator.accumulation[perspective][i], active_indices[perspective], i);
				else
#endif
					refresh_accumulator_from_scratch<false>(
						accumulator.accumulation[perspective][i], active_indices[perspective], i);
#if defined(NNUE_THREAT_FEATURES) && defined(NNUE_THREAT_INCR)
				{
					ThreatIndexList tactive;
					append_threat_active(pos, perspective, tactive);
					add_threat_rows(accumulator.accumulation[perspective][i], tactive);
				}
#endif
			}
		}
		accumulator.computed_accumulation = true;
		invalidate_score(accumulator);
	}
#endif

	// Convert input features
	// 入力特徴量を変換する
	void Transform(const Position& pos, OutputType* output, bool refresh, AccumulatorState* state) const {
        state = resolve_state(pos, state);
#if defined(NNUE_THREAT_FEATURES) && !defined(NNUE_THREAT_INCR) && defined(NNUE_THREAT_REFRESH) && defined(NNUE_THREAT_FUSED_ROWS) && defined(NNUE_THREAT_EARLY_PF)
		// [BulletOu ENG-SPD] 利きの組の行を HalfKA の累積値の更新より前に集めて先読みし、行の読み込みの待ちを更新と重ねる (結果は同じ)。
		const i8* trow[COLOR_NB][Features::ThreatHm2::kMaxKeys];
		const int tnk = collect_threat_rows8(pos, trow);
		for (int k = 0; k < tnk; ++k) {
			for (const Color c : COLOR) {
				const char* r = reinterpret_cast<const char*>(trow[c][k]);
#if defined(NNUE_THREAT_PAIR8)
				if (threat8c_) {
					for (IndexType b = 0; b < kThreatC8Stride; b += 64) _mm_prefetch(r + b, _MM_HINT_T0);
					continue;
				}
#endif
				for (IndexType b = 0; b < IndexType(threat_range_len()); b += 64) {
					_mm_prefetch(r + b, _MM_HINT_T0);
					if constexpr (kThreatRanges == 2) _mm_prefetch(r + kHalfDimensions / 2 + b, _MM_HINT_T0);
				}
			}
		}
#endif
#if defined(NNUE_THREAT_FEATURES) && defined(THREAT_TIMING)
		const u64 te0 = __rdtsc();
#endif
		EnsureAccumulator(pos, refresh, state);
		const auto& accumulation = accumulator_of(state).accumulation;
#if defined(NNUE_THREAT_FEATURES) && defined(THREAT_TIMING)
		threat_tsum()[5] += __rdtsc() - te0;
#endif

#if defined(NNUE_THREAT_FEATURES) && !defined(NNUE_THREAT_INCR)
		// [BulletOu] 利きの組の累積値を足した FT の出力 (活性化の前)。ベクトルの経路では読み込み時に足す。
#if defined(NNUE_THREAT_REFRESH)
		alignas(kCacheLineSize) BiasType threat_direct[2][kHalfDimensions];
#if defined(NNUE_THREAT_FUSED_ROWS)
		// 行の和を threat_direct に書かず、活性化のループの中で 8 ビットの行から直接足す (使えないときは tnk < 0)。
#if !defined(NNUE_THREAT_EARLY_PF)
		const i8* trow[COLOR_NB][Features::ThreatHm2::kMaxKeys];
		const int tnk = collect_threat_rows8(pos, trow);
#endif
		if (tnk < 0)
#endif
		compute_threat_direct(pos, threat_direct);
		const BiasType (*threat_src)[kHalfDimensions] = threat_direct;
#else
		update_threat(pos, state);
		const BiasType (*threat_src)[kHalfDimensions] = state->threat_acc;
#endif
#if defined(VECTOR) && !defined(NNUE_SMALL_SFNN_FT) && defined(USE_ELEMENT_WISE_MULTIPLY)
#define NNUE_FT_ACC(c) (accumulation[c][0])
#define NNUE_THREAT_FUSED 1
#else
		alignas(kCacheLineSize) BiasType threat_sum[2][kHalfDimensions];
		for (int c = 0; c < 2; ++c) {
			const BiasType* a = accumulation[c][0];
			const BiasType* t = threat_src[c];
			for (IndexType j = 0; j < kHalfDimensions; ++j) threat_sum[c][j] = BiasType(a[j] + t[j]);
		}
#define NNUE_FT_ACC(c) (threat_sum[c])
#endif
#else
#define NNUE_FT_ACC(c) (accumulation[c][0])
#endif

#if defined(USE_ELEMENT_WISE_MULTIPLY)

#if defined(VECTOR) && !defined(NNUE_SMALL_SFNN_FT)
			// Packed output is sizeof(vec_t) bytes for each SIMD register
#if defined(USE_AVX512)
			constexpr IndexType OutputChunkSize = 64;
#else
			constexpr IndexType OutputChunkSize = kSimdWidth;
#endif
		static_assert((kHalfDimensions / 2) % OutputChunkSize == 0);
		constexpr IndexType NumOutputChunks = kHalfDimensions / 2 / OutputChunkSize;

		vec_t Zero = vec_zero();
		vec_t One = vec_set_16(127 * 2);

		const Color perspectives[2] = { pos.side_to_move(), ~pos.side_to_move() };
		for (IndexType p = 0; p < 2; ++p) {
			const IndexType offset = (kHalfDimensions / 2) * p;

			const vec_t* in0 = reinterpret_cast<const vec_t*>(&(NNUE_FT_ACC(perspectives[p])[0]));
			const vec_t* in1 = reinterpret_cast<const vec_t*>(&(NNUE_FT_ACC(perspectives[p])[kHalfDimensions / 2]));
			vec_t* out = reinterpret_cast<vec_t*>(output + offset);
#if defined(NNUE_THREAT_FUSED)
			const vec_t* t0 = reinterpret_cast<const vec_t*>(&(threat_src[perspectives[p]][0]));
			const vec_t* t1 = reinterpret_cast<const vec_t*>(&(threat_src[perspectives[p]][kHalfDimensions / 2]));
			// 幅 K のときは各半分の先頭 K/2 要素 (= kThreatVecs 個の vec) にだけ Threat の値がある。
			constexpr IndexType kThreatVecs = (IndexType(NNUE_THREAT_WIDTH) == kHalfDimensions ? kHalfDimensions : IndexType(NNUE_THREAT_WIDTH) / 2) * sizeof(BiasType) / sizeof(vec_t);
#define NNUE_IN0(i) ((i) < kThreatVecs ? vec_add_16(in0[i], t0[i]) : in0[i])
#define NNUE_IN1(i) ((i) < kThreatVecs ? vec_add_16(in1[i], t1[i]) : in1[i])
#else
#define NNUE_IN0(i) in0[i]
#define NNUE_IN1(i) in1[i]
#endif

			constexpr int shift =
#if defined(USE_SSE2)
				7;
#else
				6;
#endif

#if defined(NNUE_THREAT_FUSED_ROWS) && defined(NNUE_THREAT_FUSED) && defined(USE_AVX2) && !defined(USE_AVX512)
			if (tnk >= 0) {
				const i8* const* rows = trow[perspectives[p]];
				constexpr IndexType kThreatChunks = kThreatVecs / 2;
				for (IndexType j = 0; j < NumOutputChunks; ++j)
				{
					vec_t a0 = in0[j * 2 + 0], b0 = in0[j * 2 + 1], a1 = in1[j * 2 + 0], b1 = in1[j * 2 + 1];
					if (j < kThreatChunks) {
						__m256i s0a = _mm256_setzero_si256(), s0b = s0a, s1a = s0a, s1b = s0a;
#if defined(NNUE_THREAT_PAIR8)
						// [BulletOu ENG-SPD] 2 本の行を 8 ビットのまま交互に並べ (unpack)、maddubs (1×a + 1×b) で 16 ビットの和にする (Stockfish e08dfa80 の手)。
						// 32 バイトを 64 ビット単位で (0,2,1,3) に並べ替えると、unpacklo が要素 0..15、unpackhi が 16..31 の自然な順になる。和は元と同じ (飽和しない)。
						const __m256i ones8 = _mm256_set1_epi8(1);
						static_assert(IndexType(NNUE_THREAT_WIDTH) < kHalfDimensions, "PAIR8 は幅 < FT の幅のときだけ");
						int k = 0;
						if (threat8c_) {
						for (; k + 1 < tnk; k += 2) {
							const i8* ra = rows[k] + j * 32;
							const i8* rb = rows[k + 1] + j * 32;
							const __m256i a0v = _mm256_load_si256(reinterpret_cast<const __m256i*>(ra));
							const __m256i b0v = _mm256_load_si256(reinterpret_cast<const __m256i*>(rb));
							s0a = _mm256_add_epi16(s0a, _mm256_maddubs_epi16(ones8, _mm256_unpacklo_epi8(a0v, b0v)));
							s0b = _mm256_add_epi16(s0b, _mm256_maddubs_epi16(ones8, _mm256_unpackhi_epi8(a0v, b0v)));
							const __m256i a1v = _mm256_load_si256(reinterpret_cast<const __m256i*>(ra + kThreatC8Half));
							const __m256i b1v = _mm256_load_si256(reinterpret_cast<const __m256i*>(rb + kThreatC8Half));
							s1a = _mm256_add_epi16(s1a, _mm256_maddubs_epi16(ones8, _mm256_unpacklo_epi8(a1v, b1v)));
							s1b = _mm256_add_epi16(s1b, _mm256_maddubs_epi16(ones8, _mm256_unpackhi_epi8(a1v, b1v)));
						}
						if (k < tnk) {  // 奇数本の残りの 1 本は 0 の行と組にする
							const i8* ra = rows[k] + j * 32;
							const __m256i z = _mm256_setzero_si256();
							const __m256i a0v = _mm256_load_si256(reinterpret_cast<const __m256i*>(ra));
							const __m256i a1v = _mm256_load_si256(reinterpret_cast<const __m256i*>(ra + kThreatC8Half));
							s0a = _mm256_add_epi16(s0a, _mm256_maddubs_epi16(ones8, _mm256_unpacklo_epi8(a0v, z)));
							s0b = _mm256_add_epi16(s0b, _mm256_maddubs_epi16(ones8, _mm256_unpackhi_epi8(a0v, z)));
							s1a = _mm256_add_epi16(s1a, _mm256_maddubs_epi16(ones8, _mm256_unpacklo_epi8(a1v, z)));
							s1b = _mm256_add_epi16(s1b, _mm256_maddubs_epi16(ones8, _mm256_unpackhi_epi8(a1v, z)));
						}
						k = tnk;
						}
						for (; k < tnk; ++k) {
#else
						for (int k = 0; k < tnk; ++k) {
#endif
							const i8* r = rows[k] + j * 32;
							s0a = _mm256_add_epi16(s0a, _mm256_cvtepi8_epi16(_mm_load_si128(reinterpret_cast<const __m128i*>(r))));
							s0b = _mm256_add_epi16(s0b, _mm256_cvtepi8_epi16(_mm_load_si128(reinterpret_cast<const __m128i*>(r + 16))));
							s1a = _mm256_add_epi16(s1a, _mm256_cvtepi8_epi16(_mm_load_si128(reinterpret_cast<const __m128i*>(r + kHalfDimensions / 2))));
							s1b = _mm256_add_epi16(s1b, _mm256_cvtepi8_epi16(_mm_load_si128(reinterpret_cast<const __m128i*>(r + kHalfDimensions / 2 + 16))));
						}
						a0 = _mm256_add_epi16(a0, _mm256_slli_epi16(s0a, 1));
						b0 = _mm256_add_epi16(b0, _mm256_slli_epi16(s0b, 1));
						a1 = _mm256_add_epi16(a1, _mm256_slli_epi16(s1a, 1));
						b1 = _mm256_add_epi16(b1, _mm256_slli_epi16(s1b, 1));
					}
					const vec_t sum0a = vec_slli_16(vec_max_16(vec_min_16(a0, One), Zero), shift);
					const vec_t sum0b = vec_slli_16(vec_max_16(vec_min_16(b0, One), Zero), shift);
					const vec_t sum1a = vec_min_16(a1, One);
					const vec_t sum1b = vec_min_16(b1, One);
					out[j] = vec_packus_16(vec_mulhi_16(sum0a, sum1a), vec_mulhi_16(sum0b, sum1b));
				}
				continue;
			}
#endif

			for (IndexType j = 0; j < NumOutputChunks; ++j)
			{
				const vec_t sum0a =
					vec_slli_16(vec_max_16(vec_min_16(NNUE_IN0(j * 2 + 0), One), Zero), shift);
				const vec_t sum0b =
					vec_slli_16(vec_max_16(vec_min_16(NNUE_IN0(j * 2 + 1), One), Zero), shift);
				const vec_t sum1a = vec_min_16(NNUE_IN1(j * 2 + 0), One);
				const vec_t sum1b = vec_min_16(NNUE_IN1(j * 2 + 1), One);

				const vec_t pa = vec_mulhi_16(sum0a, sum1a);
				const vec_t pb = vec_mulhi_16(sum0b, sum1b);

				out[j] = vec_packus_16(pa, pb);
			}

		}

#else
		constexpr int shift =
#if defined(VECTOR) && !defined(USE_SSE2)
			6;
#else
			7;
#endif

		const Color perspectives[2] = { pos.side_to_move(), ~pos.side_to_move() };
		for (IndexType p = 0; p < 2; ++p) {
			const IndexType offset = (kHalfDimensions / 2) * p;

			for (IndexType j = 0; j < kHalfDimensions / 2; ++j)
			{
				BiasType sum0 = NNUE_FT_ACC(perspectives[p])[j];
				BiasType sum1 = NNUE_FT_ACC(perspectives[p])[j + kHalfDimensions / 2];
				sum0 = std::clamp<BiasType>(sum0, 0, 127 * 2);
				sum1 = std::clamp<BiasType>(sum1, 0, 127 * 2);
				const int product = (int(sum0) << shift) * int(sum1);
				const int value = product >> 16;
				output[offset + j] = static_cast<OutputType>(std::clamp(value, 0, 255));
			}

		}
#endif

#else

		// 以下は旧NNUEのコード。
		// ループ本体がx86とNEONで異なる（2入力→1出力 vs 1入力→1出力）ため、
		// kNumChunksの意味自体がアーキテクチャごとに違うため、共通化しにくい。触らないことにする。

#if defined(USE_AVX512)
		constexpr IndexType kNumChunks = kHalfDimensions / (kSimdWidth * 2);
		static_assert(kHalfDimensions % (kSimdWidth * 2) == 0);
		const __m512i kControl = _mm512_setr_epi64(0, 2, 4, 6, 1, 3, 5, 7);
		const __m512i kZero    = _mm512_setzero_si512();

#elif defined(USE_AVX2)
		constexpr IndexType kNumChunks = kHalfDimensions / kSimdWidth;
		constexpr int       kControl   = 0b11011000;
		const __m256i       kZero      = _mm256_setzero_si256();

#elif defined(USE_SSE2)
		constexpr IndexType kNumChunks = kHalfDimensions / kSimdWidth;
#if defined(USE_SSE41)
		const __m128i kZero = _mm_setzero_si128();
#else  // SSE41非対応だがSSE2は使える環境
		const __m128i k0x80s = _mm_set1_epi8(-128);
#endif

#elif defined(USE_MMX)
		// USE_MMX を config.h では現状、有効化することがないので dead code
		constexpr IndexType kNumChunks = kHalfDimensions / kSimdWidth;
		const __m64         k0x80s     = _mm_set1_pi8(-128);

#elif defined(USE_NEON)
		constexpr IndexType kNumChunks = kHalfDimensions / (kSimdWidth / 2);
		const int8x8_t      kZero      = {0};
#endif
		const Color perspectives[2] = {pos.side_to_move(), ~pos.side_to_move()};
		for (IndexType p = 0; p < 2; ++p) {
			const IndexType offset = kHalfDimensions * p;
#if defined(USE_AVX512)
			auto out = reinterpret_cast<__m512i*>(&output[offset]);
			for (IndexType j = 0; j < kNumChunks; ++j) {
				__m512i sum0 =
				    _mm512_load_si512(&reinterpret_cast<const __m512i*>(accumulation[perspectives[p]][0])[j * 2 + 0]);
				__m512i sum1 =
				    _mm512_load_si512(&reinterpret_cast<const __m512i*>(accumulation[perspectives[p]][0])[j * 2 + 1]);
				for (IndexType i = 1; i < kRefreshTriggers.size(); ++i) {
					sum0 = _mm512_add_epi16(
					    sum0,
					    reinterpret_cast<const __m512i*>(accumulation[perspectives[p]][i])[j * 2 + 0]);
					sum1 = _mm512_add_epi16(
					    sum1,
					    reinterpret_cast<const __m512i*>(accumulation[perspectives[p]][i])[j * 2 + 1]);
				}
				_mm512_store_si512(&out[j], _mm512_permutexvar_epi64(
								 kControl, _mm512_max_epi8(_mm512_packs_epi16(sum0, sum1), kZero)));
			}

#elif defined(USE_AVX2)
			auto out = reinterpret_cast<__m256i*>(&output[offset]);
			for (IndexType j = 0; j < kNumChunks; ++j) {
					__m256i sum0 =
					    _mm256_loadu_si256(&reinterpret_cast<const __m256i*>(accumulation[perspectives[p]][0])[j * 2 + 0]);
					__m256i sum1 =
					    _mm256_loadu_si256(&reinterpret_cast<const __m256i*>(accumulation[perspectives[p]][0])[j * 2 + 1]);
					for (IndexType i = 1; i < kRefreshTriggers.size(); ++i) {
						sum0 = _mm256_add_epi16(
							sum0,
							_mm256_loadu_si256(&reinterpret_cast<const __m256i*>(accumulation[perspectives[p]][i])[j * 2 + 0]));
						sum1 = _mm256_add_epi16(
							sum1,
							_mm256_loadu_si256(&reinterpret_cast<const __m256i*>(accumulation[perspectives[p]][i])[j * 2 + 1]));
					}
					_mm256_store_si256(&out[j], _mm256_permute4x64_epi64(
									 _mm256_max_epi8(_mm256_packs_epi16(sum0, sum1), kZero), kControl));
			}

#elif defined(USE_SSE2)
			auto out = reinterpret_cast<__m128i*>(&output[offset]);
			for (IndexType j = 0; j < kNumChunks; ++j) {
				__m128i sum0 =
				    _mm_load_si128(&reinterpret_cast<const __m128i*>(accumulation[perspectives[p]][0])[j * 2 + 0]);
				__m128i sum1 =
				    _mm_load_si128(&reinterpret_cast<const __m128i*>(accumulation[perspectives[p]][0])[j * 2 + 1]);
				for (IndexType i = 1; i < kRefreshTriggers.size(); ++i) {
					sum0 = _mm_add_epi16(sum0,
					                     reinterpret_cast<const __m128i*>(accumulation[perspectives[p]][i])[j * 2 + 0]);
					sum1 = _mm_add_epi16(sum1,
					                     reinterpret_cast<const __m128i*>(accumulation[perspectives[p]][i])[j * 2 + 1]);
				}

				const __m128i packedbytes = _mm_packs_epi16(sum0, sum1);
				_mm_store_si128(&out[j],
#if defined(USE_SSE41)
				                _mm_max_epi8(packedbytes, kZero)
#else  // SSE41非対応だがSSE2は使える環境
				                _mm_subs_epi8(_mm_adds_epi8(packedbytes, k0x80s), k0x80s)
#endif
				);
			}

#elif defined(USE_MMX)
			// USE_MMX を config.h では現状、有効化することがないので dead code
			auto out = reinterpret_cast<__m64*>(&output[offset]);
			for (IndexType j = 0; j < kNumChunks; ++j) {
				__m64       sum0 = *(&reinterpret_cast<const __m64*>(accumulation[perspectives[p]][0])[j * 2 + 0]);
				__m64       sum1 = *(&reinterpret_cast<const __m64*>(accumulation[perspectives[p]][0])[j * 2 + 1]);
				const __m64 packedbytes = _mm_packs_pi16(sum0, sum1);
				out[j]                  = _mm_subs_pi8(_mm_adds_pi8(packedbytes, k0x80s), k0x80s);
			}

#elif defined(USE_NEON)
			const auto out = reinterpret_cast<int8x8_t*>(&output[offset]);
			for (IndexType j = 0; j < kNumChunks; ++j) {
				int16x8_t sum = reinterpret_cast<const int16x8_t*>(accumulation[perspectives[p]][0])[j];
				for (IndexType i = 1; i < kRefreshTriggers.size(); ++i) {
					sum = vaddq_s16(sum, reinterpret_cast<const int16x8_t*>(accumulation[perspectives[p]][i])[j]);
				}
				out[j] = vmax_s8(vqmovn_s16(sum), kZero);
			}
#else
			for (IndexType j = 0; j < kHalfDimensions; ++j) {
				BiasType sum = accumulation[perspectives[p]][0][j];
				for (IndexType i = 1; i < kRefreshTriggers.size(); ++i) {
					sum += accumulation[perspectives[p]][i][j];
				}
				output[offset + j] = static_cast<OutputType>(std::clamp<int>(sum, 0, 127));
			}
#endif
		}
#if defined(USE_MMX)
		// USE_MMX を config.h では現状、有効化することがないので dead code
		_mm_empty();
#endif
#endif
#undef NNUE_FT_ACC
#undef NNUE_THREAT_FUSED
#undef NNUE_IN0
#undef NNUE_IN1
	}

#if defined(NNUE_THREAT_FEATURES)
	// [BulletOu] 利きの組の累積値を求める。元にする候補は (1) 計算済みの祖先 (最大 8 手前) と (2) スレッドごとの記憶
	// (視点 × 反転の有無ごとに、最後に計算した局面の鍵の列と累積値)。玉の反転が同じ候補のうち、差 (消えた組 + 増えた組)
	// の最も少ないものから差分で求め、差が組の数以上なら足し直す。
	struct ThreatCacheEntry {
		alignas(64) BiasType acc[kHalfDimensions];
		u32 keys[Features::ThreatHm2::kMaxKeys];
		u32 gen = 0;
		u16 n = 0;
	};

	static int threat_diff(const u32* a, int an, const u32* b, int bn, u32* removed, int& nr, u32* added, int& na, int limit) {
		// 昇順の 2 列の差。limit を超えたら打ち切って limit + 1 を返す。
		int i = 0, j = 0;
		nr = na = 0;
		while (i < an && j < bn) {
			if (a[i] == b[j]) { ++i; ++j; }
			else if (a[i] < b[j]) removed[nr++] = a[i++];
			else added[na++] = b[j++];
			if (nr + na > limit) return limit + 1;
		}
		while (i < an) { removed[nr++] = a[i++]; if (nr + na > limit) return limit + 1; }
		while (j < bn) { added[na++] = b[j++]; if (nr + na > limit) return limit + 1; }
		return nr + na;
	}

	void apply_threat_diff(const BiasType* src, BiasType* dst, Color c, bool mirror,
	                       const u32* removed, int nr, const u32* added, int na) const {
		using T = Features::ThreatHm2;
		const WeightType* rrow[T::kMaxKeys];
		const WeightType* arow[T::kMaxKeys];
#if defined(NNUE_THREAT_INT8) && defined(USE_AVX2)
		if (threat8_) {
			const i8* r8[T::kMaxKeys];
			const i8* a8[T::kMaxKeys];
			for (int k = 0; k < nr; ++k) { r8[k] = threat_row8(T::index_of(removed[k], c, mirror)); prefetch_row8(r8[k]); }
			for (int k = 0; k < na; ++k) { a8[k] = threat_row8(T::index_of(added[k], c, mirror)); prefetch_row8(a8[k]); }
			constexpr IndexType kVecs = kHalfDimensions / 16;
			const __m256i* s = reinterpret_cast<const __m256i*>(src);
			__m256i* d = reinterpret_cast<__m256i*>(dst);
			for (IndexType j = 0; j < kVecs; ++j) {
				// 8 ビットの重みは読み込み時の 2 倍の尺度の半分を持つので、和を作ってから 2 倍する
				__m256i delta = _mm256_setzero_si256();
				for (int k = 0; k < nr; ++k)
					delta = _mm256_sub_epi16(delta, _mm256_cvtepi8_epi16(_mm_load_si128(reinterpret_cast<const __m128i*>(r8[k] + j * 16))));
				for (int k = 0; k < na; ++k)
					delta = _mm256_add_epi16(delta, _mm256_cvtepi8_epi16(_mm_load_si128(reinterpret_cast<const __m128i*>(a8[k] + j * 16))));
				_mm256_store_si256(&d[j], _mm256_add_epi16(_mm256_load_si256(&s[j]), _mm256_slli_epi16(delta, 1)));
			}
			return;
		}
#endif
		for (int k = 0; k < nr; ++k) { rrow[k] = threat_row(T::index_of(removed[k], c, mirror)); prefetch_row(rrow[k]); }
		for (int k = 0; k < na; ++k) { arow[k] = threat_row(T::index_of(added[k], c, mirror)); prefetch_row(arow[k]); }
#if defined(VECTOR)
		constexpr IndexType kVecs = kHalfDimensions * sizeof(BiasType) / sizeof(vec_t);
		static_assert(kHalfDimensions * sizeof(BiasType) % sizeof(vec_t) == 0);
		const vec_t* s = reinterpret_cast<const vec_t*>(src);
		vec_t* d = reinterpret_cast<vec_t*>(dst);
		for (IndexType j = 0; j < kVecs; ++j) {
			vec_t v = vec_load(&s[j]);
			for (int k = 0; k < nr; ++k) v = vec_sub_16(v, vec_load(reinterpret_cast<const vec_t*>(rrow[k]) + j));
			for (int k = 0; k < na; ++k) v = vec_add_16(v, vec_load(reinterpret_cast<const vec_t*>(arow[k]) + j));
			vec_store(&d[j], v);
		}
#else
		if (dst != src) std::copy_n(src, kHalfDimensions, dst);
		for (int k = 0; k < nr; ++k)
			for (IndexType j = 0; j < kHalfDimensions; ++j) dst[j] -= rrow[k][j];
		for (int k = 0; k < na; ++k)
			for (IndexType j = 0; j < kHalfDimensions; ++j) dst[j] += arow[k][j];
#endif
	}

#if !defined(NNUE_THREAT_REFRESH) && !defined(NNUE_THREAT_INCR)
#if !defined(NNUE_THREAT_SKIP_CACHE)
#define NNUE_THREAT_SKIP_CACHE 0
#endif
	void update_threat(const Position& pos, AccumulatorState* state) const {
		if (state->threat_computed) return;
		using T = Features::ThreatHm2;
		static thread_local ThreatCacheEntry cache[2][2];  // [視点][反転]
#if defined(THREAT_TIMING)
		u64 tt0 = __rdtsc();
#define TT_MARK(i) do { u64 tn = __rdtsc(); threat_tsum()[i] += tn - tt0; tt0 = tn; } while (0)
#else
#define TT_MARK(i) do {} while (0)
#endif
		const int n = T::collect_keys(pos, state->threat_keys);
		TT_MARK(0);
		state->threat_num = u16(n);
		const u32* keys = state->threat_keys;
		const bool mir[2] = {T::mirror_of(pos, BLACK), T::mirror_of(pos, WHITE)};

		const AccumulatorState* anc = state->previous;
		for (int d = 0; anc && !anc->threat_computed && d < 8; ++d) anc = anc->previous;
		if (anc && !anc->threat_computed) anc = nullptr;

		u32 ra[T::kMaxKeys], aa[T::kMaxKeys], rc[T::kMaxKeys], ac[T::kMaxKeys];
		int nra = 0, naa = 0, cost_anc = n;
		if (anc) cost_anc = threat_diff(anc->threat_keys, anc->threat_num, keys, n, ra, nra, aa, naa, n);
		TT_MARK(1);

		for (const Color c : COLOR) {
			BiasType* acc = state->threat_acc[c];
			ThreatCacheEntry& e = cache[c][mir[c]];
			const int ca = (anc && anc->threat_mirror[c] == mir[c]) ? cost_anc : n;
			int nrc = 0, nac = 0, cc = n;
			if (e.gen == threat_generation_ && ca > NNUE_THREAT_SKIP_CACHE) {
				const int limit = std::min(ca, n) - 1;
				if (limit >= 0) cc = threat_diff(e.keys, e.n, keys, n, rc, nrc, ac, nac, limit);
			}
			TT_MARK(2);
#if defined(THREAT_STATS)
			{
				static thread_local u64 st_p = 0, st_ref = 0, st_cache = 0, st_anc = 0, st_rows = 0;
				++st_p;
				if (cc < ca && cc < n) { ++st_cache; st_rows += cc; }
				else if (ca < n) { ++st_anc; st_rows += ca; }
				else { ++st_ref; st_rows += n; }
				if ((st_p & ((1 << 21) - 1)) == 0)
					std::fprintf(stderr, "threat_stats persp %llu cache %.3f anc %.3f refresh %.3f rows/persp %.2f\n",
					             (unsigned long long)st_p, double(st_cache) / st_p, double(st_anc) / st_p,
					             double(st_ref) / st_p, double(st_rows) / st_p);
			}
#endif
			if (cc < ca && cc < n) apply_threat_diff(e.acc, acc, c, mir[c], rc, nrc, ac, nac);
			else if (ca < n) apply_threat_diff(anc->threat_acc[c], acc, c, mir[c], ra, nra, aa, naa);
			else refresh_threat(state, c, mir[c]);
			TT_MARK(3);
			state->threat_mirror[c] = mir[c];
			// 記憶を更新
			std::copy_n(acc, kHalfDimensions, e.acc);
			std::copy_n(keys, n, e.keys);
			e.n = u16(n);
			e.gen = threat_generation_;
			TT_MARK(4);
		}
		state->threat_computed = true;
#if defined(THREAT_TIMING)
		{
			u64* t = threat_tsum();
			if ((++t[7] & ((1 << 21) - 1)) == 0)
				std::fprintf(stderr, "threat_timing evals %llu cycles/eval: collect %.0f anc_diff %.0f cache_diff %.0f apply %.0f cache_copy %.0f | ft_ensure %.0f transform_rest %.0f\n",
				             (unsigned long long)t[7], double(t[0]) / t[7], double(t[1]) / t[7], double(t[2]) / t[7],
				             double(t[3]) / t[7], double(t[4]) / t[7], double(t[5]) / t[7], double(t[6]) / t[7]);
		}
#endif
#undef TT_MARK
	}
#endif  // !NNUE_THREAT_REFRESH
	static u64* threat_tsum() { static thread_local u64 t[8] = {}; return t; }

	// [BulletOu] 差分を使わず、その局面の利きの組の行を足すだけで Threat の分を求める (組の少ない CrossSide 向け)。
	// [BulletOu] NNUE_THREAT_WIDTH = K (< kHalfDimensions) なら、Threat の重みは掛け合わせの両半分の先頭 K/2 列ずつ
	// (並べ替え後も同じ範囲: 並べ替えは 32 / 64 要素の塊の中だけ) にしかないので、その範囲だけ足す (学習器の --threat-width)。
	static constexpr IndexType kThreatWidth = NNUE_THREAT_WIDTH;
	static_assert(kThreatWidth % 64 == 0 && kThreatWidth <= kHalfDimensions);
	static constexpr int kThreatRanges = kThreatWidth == kHalfDimensions ? 1 : 2;
	static constexpr IndexType threat_range_begin(int r) { return r == 0 ? 0 : kHalfDimensions / 2; }
	static constexpr IndexType threat_range_len() { return kThreatWidth == kHalfDimensions ? kHalfDimensions : kThreatWidth / 2; }

#if defined(NNUE_THREAT_FUSED_ROWS)
	// 両視点の 8 ビットの行の先頭を rows に書き、組の数を返す。CrossSide・8 ビットの行・AVX2 以外は -1。
	int collect_threat_rows8([[maybe_unused]] const Position& pos, [[maybe_unused]] const i8* (*rows)[Features::ThreatHm2::kMaxKeys]) const {
		using T = Features::ThreatHm2;
#if defined(NNUE_THREAT_INT8) && defined(USE_AVX2) && !defined(USE_AVX512)
		if constexpr (T::kProfile == 10) {
			if (threat8_) {
				const bool mir[COLOR_NB] = { T::mirror_of(pos, BLACK), T::mirror_of(pos, WHITE) };
				u32 idx[COLOR_NB][T::kMaxKeys];
				const int nk = T::collect_indices_cross(pos, mir, idx[BLACK], idx[WHITE]);
#if defined(NNUE_THREAT_PAIR8)
				if (threat8c_) {
					for (int k = 0; k < nk; ++k) {
						rows[BLACK][k] = threat8c_base() + usize(kThreatC8Stride) * idx[BLACK][k];
						rows[WHITE][k] = threat8c_base() + usize(kThreatC8Stride) * idx[WHITE][k];
					}
					return nk;
				}
#endif
				const i8* base8 = threat_row8(0);
				for (int k = 0; k < nk; ++k) {
					rows[BLACK][k] = base8 + usize(kHalfDimensions) * idx[BLACK][k];
					rows[WHITE][k] = base8 + usize(kHalfDimensions) * idx[WHITE][k];
				}
				return nk;
			}
		}
#endif
		return -1;
	}
#endif

	void compute_threat_direct(const Position& pos, BiasType (*out)[kHalfDimensions]) const {
		using T = Features::ThreatHm2;
#if defined(NNUE_THREAT_FASTIDX) && defined(NNUE_THREAT_INT8) && defined(USE_AVX2)
		// 鍵を作らず、列挙しながら両視点の行の番号を表引きで求める (CrossSide・8 ビットの行のとき)。
		if constexpr (T::kProfile == 10) {
			if (threat8_) {
#if defined(THREAT_DIRECT_TIMING)
				const u64 ft0 = __rdtsc();
#endif
				const bool mir[COLOR_NB] = { T::mirror_of(pos, BLACK), T::mirror_of(pos, WHITE) };
				u32 idx[COLOR_NB][T::kMaxKeys];
				const int nk = T::collect_indices_cross(pos, mir, idx[BLACK], idx[WHITE]);
#if defined(THREAT_DIRECT_TIMING)
				const u64 ft1 = __rdtsc();
				struct FT { u64 c = 0, r = 0, n = 0, k = 0; };
				static thread_local FT ft;
				struct FTEnd { u64 t1; FT& d; ~FTEnd() { d.r += __rdtsc() - t1; if ((++d.n & ((1 << 21) - 1)) == 0) std::fprintf(stderr, "threat_direct calls %llu keys/call %.2f cycles: collect %.0f rows %.0f\n", (unsigned long long)d.n, double(d.k) / d.n, double(d.c) / d.n, double(d.r) / d.n); } } ftend{ft1, ft};
				ft.c += ft1 - ft0; ft.k += nk;
#endif
				for (const Color c : COLOR) {
					const i8* base8 = threat_row8(0);
					const u32* ic = idx[c];
					__m256i* d = reinterpret_cast<__m256i*>(out[c]);
					for (int r = 0; r < kThreatRanges; ++r) {
						const IndexType j0 = threat_range_begin(r) / 16, j1 = j0 + threat_range_len() / 16;
						for (IndexType j = j0; j < j1; ++j) {
							__m256i v = _mm256_setzero_si256();
							for (int k = 0; k < nk; ++k)
								v = _mm256_add_epi16(v, _mm256_cvtepi8_epi16(_mm_load_si128(reinterpret_cast<const __m128i*>(base8 + usize(kHalfDimensions) * ic[k] + j * 16))));
							_mm256_store_si256(&d[j], _mm256_slli_epi16(v, 1));
						}
					}
				}
				return;
			}
		}
#endif
#if defined(NNUE_THREAT_DEFENDED) || defined(NNUE_THREAT_KINGZONE)
		{
			// 守られているかの印と TKZ は collect_indices_cross でだけ求める (鍵の経路は使わない)。8 ビットの速い経路を通らないときの予備。
			const bool mir[COLOR_NB] = { T::mirror_of(pos, BLACK), T::mirror_of(pos, WHITE) };
			u32 idx[COLOR_NB][T::kMaxKeys];
			const int nk = T::collect_indices_cross(pos, mir, idx[BLACK], idx[WHITE]);
			for (const Color c : COLOR) {
				BiasType* acc = out[c];
				std::fill_n(acc, kHalfDimensions, BiasType(0));
				for (int k = 0; k < nk; ++k)
					for (int r = 0; r < kThreatRanges; ++r)
						for (IndexType j = threat_range_begin(r); j < threat_range_begin(r) + threat_range_len(); ++j)
							acc[j] += threat8_ ? BiasType(int(threat_row8(idx[c][k])[j]) * 2) : threat_row(idx[c][k])[j];
			}
			return;
		}
#endif
		u32 keys[T::kMaxKeys];
		int n;
#if defined(THREAT_DIRECT_TIMING)
		const u64 dt0 = __rdtsc();
#endif
		if constexpr (T::kProfile == 10) n = T::collect_keys_cross_unsorted(pos, keys);
		else n = T::collect_keys(pos, keys);
#if defined(THREAT_DIRECT_TIMING)
		const u64 dt1 = __rdtsc();
		struct DT { u64 c = 0, r = 0, n = 0, k = 0; ~DT() {} };
		static thread_local DT dt;
		struct DTEnd { u64 t1; DT& d; ~DTEnd() { d.r += __rdtsc() - t1; if ((++d.n & ((1 << 21) - 1)) == 0) std::fprintf(stderr, "threat_direct calls %llu keys/call %.2f cycles: collect %.0f rows %.0f\n", (unsigned long long)d.n, double(d.k) / d.n, double(d.c) / d.n, double(d.r) / d.n); } } dtend{dt1, dt};
		dt.c += dt1 - dt0; dt.k += n;
#endif
		for (const Color c : COLOR) {
			const bool mir = T::mirror_of(pos, c);
#if !(defined(VECTOR) && !defined(NNUE_SMALL_SFNN_FT) && defined(USE_ELEMENT_WISE_MULTIPLY))
			// ベクトルの経路の Transform は範囲の外を読まないので、0 で埋めるのはそれ以外の経路だけ。
			if constexpr (kThreatRanges == 2) std::fill_n(out[c], kHalfDimensions, BiasType(0));
#endif
#if defined(NNUE_THREAT_INT8) && defined(USE_AVX2)
			if (threat8_) {
				const i8* rows[T::kMaxKeys];
				for (int k = 0; k < n; ++k) { rows[k] = threat_row8(T::index_of(keys[k], c, mir)); prefetch_row8(rows[k]); }
				__m256i* d = reinterpret_cast<__m256i*>(out[c]);
				for (int r = 0; r < kThreatRanges; ++r) {
					const IndexType j0 = threat_range_begin(r) / 16, j1 = j0 + threat_range_len() / 16;
					for (IndexType j = j0; j < j1; ++j) {
						__m256i v = _mm256_setzero_si256();
						for (int k = 0; k < n; ++k)
							v = _mm256_add_epi16(v, _mm256_cvtepi8_epi16(_mm_load_si128(reinterpret_cast<const __m128i*>(rows[k] + j * 16))));
						_mm256_store_si256(&d[j], _mm256_slli_epi16(v, 1));
					}
				}
				continue;
			}
#endif
#if defined(USE_AVX2)
			{
				const WeightType* rows[T::kMaxKeys];
				for (int k = 0; k < n; ++k) rows[k] = threat_row(T::index_of(keys[k], c, mir));
				__m256i* d = reinterpret_cast<__m256i*>(out[c]);
				for (int r = 0; r < kThreatRanges; ++r) {
					const IndexType j0 = threat_range_begin(r) / 16, j1 = j0 + threat_range_len() / 16;
					for (IndexType j = j0; j < j1; ++j) {
						__m256i v = _mm256_setzero_si256();
						for (int k = 0; k < n; ++k)
							v = _mm256_add_epi16(v, _mm256_load_si256(reinterpret_cast<const __m256i*>(rows[k] + j * 16)));
						_mm256_store_si256(&d[j], v);
					}
				}
				continue;
			}
#endif
			BiasType* acc = out[c];
			std::fill_n(acc, kHalfDimensions, BiasType(0));
			for (int k = 0; k < n; ++k) {
				const WeightType* w = threat_row(T::index_of(keys[k], c, mir));
				for (int r = 0; r < kThreatRanges; ++r)
					for (IndexType j = threat_range_begin(r); j < threat_range_begin(r) + threat_range_len(); ++j) acc[j] += w[j];
			}
		}
	}

	static void prefetch_row([[maybe_unused]] const WeightType* w) {
#if defined(USE_SSE2)
		const char* p = reinterpret_cast<const char*>(w);
		for (usize b = 0; b < kHalfDimensions * sizeof(WeightType); b += 64 * 4)
			_mm_prefetch(p + b, _MM_HINT_T0);
#endif
	}

#if !defined(NNUE_THREAT_REFRESH) && !defined(NNUE_THREAT_INCR)
	void refresh_threat(AccumulatorState* state, Color c, bool mirror) const {
		using T = Features::ThreatHm2;
		BiasType* acc = state->threat_acc[c];
		std::fill_n(acc, kHalfDimensions, BiasType(0));
		if (threat8_) {
			for (int k = 0; k < state->threat_num; ++k) {
				const i8* w = threat_row8(T::index_of(state->threat_keys[k], c, mirror));
				for (IndexType j = 0; j < kHalfDimensions; ++j) acc[j] += BiasType(int(w[j]) * 2);
			}
			return;
		}
		for (int k = 0; k < state->threat_num; ++k) {
			const WeightType* w = threat_row(T::index_of(state->threat_keys[k], c, mirror));
			for (IndexType j = 0; j < kHalfDimensions; ++j) acc[j] += w[j];
		}
	}
#endif  // !NNUE_THREAT_REFRESH

	// Threat の行を 8 ビットに詰める (読み込み時の 2 倍の尺度の値 v が偶数で |v/2| <= 127 のときだけ)。
	// 詰めた行は Threat の領域の先頭から 1 行 kHalfDimensions バイトで並ぶ (並べ替えの順は 16 ビットのときと同じ)。
	bool pack_threat8() {
		WeightType* base = weights_ + usize(kHalfDimensions) * kInputDimensions;
		const usize total = usize(kHalfDimensions) * kThreatDimensions;
		for (usize i = 0; i < total; ++i) {
			const int v = base[i];
			if ((v & 1) || v / 2 > 127 || v / 2 < -127) return false;
		}
		i8* dst = reinterpret_cast<i8*>(base);
		for (usize i = 0; i < total; ++i) dst[i] = i8(base[i] / 2);  // 前から詰めるので読む前に上書きしない
		return true;
	}

	const i8* threat_row8(u32 tidx) const {
		return reinterpret_cast<const i8*>(weights_ + usize(kHalfDimensions) * kInputDimensions) + usize(kHalfDimensions) * tidx;
	}

	static void prefetch_row8([[maybe_unused]] const i8* w) {
#if defined(USE_SSE2)
		const char* p = reinterpret_cast<const char*>(w);
		for (usize b = 0; b < kHalfDimensions; b += 64 * 4)
			_mm_prefetch(p + b, _MM_HINT_T0);
#endif
	}

	const WeightType* threat_row(u32 tidx) const {
#if defined(THREAT_PROF_SMALLTABLE)
		tidx %= THREAT_PROF_SMALLTABLE;
#endif
		return weights_ + usize(kHalfDimensions) * (usize(kInputDimensions) + tidx);
	}

#if !defined(NNUE_THREAT_REFRESH) && !defined(NNUE_THREAT_INCR)
#if defined(ENABLE_TEST_CMD)
   public:
	// テスト用: 差分で求めた利きの組の累積値と、足し直した値が一致するか
	bool CheckThreatForTest(const Position& pos, AccumulatorState* state) const {
		update_threat(pos, state);
		alignas(kCacheLineSize) BiasType saved[2][kHalfDimensions];
		std::copy_n(&state->threat_acc[0][0], 2 * kHalfDimensions, &saved[0][0]);
		bool ok = true;
		for (const Color c : COLOR) {
			refresh_threat(state, c, state->threat_mirror[c]);
			for (IndexType j = 0; j < kHalfDimensions; ++j) ok &= saved[c][j] == state->threat_acc[c][j];
		}
		std::copy_n(&saved[0][0], 2 * kHalfDimensions, &state->threat_acc[0][0]);
		return ok;
	}
   private:
#endif
#endif  // !NNUE_THREAT_REFRESH
#endif

   private:
	static void order_packs([[maybe_unused]] uint64_t* v) {
#if defined(USE_AVX512)  // _mm512_set_epi32 packs in the order [15 11 7 3 14 10 6 2 13 9 5 1 12 8 4 0]
		uint64_t tmp0 = v[4], tmp1 = v[5];
		v[4] = v[6], v[5] = v[7];
		v[6] = tmp0, v[7] = tmp1;
		tmp0 = v[8], tmp1 = v[9];
		v[8] = v[12], v[9] = v[13];
		v[12] = v[10], v[13] = v[11];
		v[10] = tmp0, v[11] = tmp1;
#elif defined(USE_AVX2)  // _mm256_set_epi32 packs in the order [7 3 6 2 5 1 4 0]
		uint64_t tmp0 = v[2], tmp1 = v[3];
		v[2] = v[4], v[3] = v[5];
		v[4] = tmp0, v[5] = tmp1;
#endif
	}

	static void inverse_order_packs([[maybe_unused]] uint64_t* v) {
#if defined(USE_AVX512)
		uint64_t tmp0 = v[2], tmp1 = v[3];
		v[2] = v[4], v[3] = v[5];
		v[4] = v[8], v[5] = v[9];
		v[8] = tmp0, v[9] = tmp1;
		tmp0 = v[6], tmp1 = v[7];
		v[6] = v[12], v[7] = v[13];
		v[12] = v[10], v[13] = v[11];
		v[10] = tmp0, v[11] = tmp1;
#elif defined(USE_AVX2)  // Inverse _mm256_packs_epi16 ordering
		uint64_t tmp0 = v[2], tmp1 = v[3];
		v[2] = v[4], v[3] = v[5];
		v[4] = tmp0, v[5] = tmp1;
#endif
	}

	void permute_weights([[maybe_unused]] void (*order_fn)(uint64_t*)) const {
#if defined(USE_AVX2)
#if defined(USE_AVX512)
		constexpr IndexType di = 16;
#else
		constexpr IndexType di = 8;
#endif
		uint64_t* b = reinterpret_cast<uint64_t*>(const_cast<BiasType*>(&biases_[0]));
		for (IndexType i = 0; i < kHalfDimensions * sizeof(BiasType) / sizeof(uint64_t); i += di)
			order_fn(&b[i]);

		for (usize j = 0; j < kWeightRows; ++j)
		{
			uint64_t* w =
				reinterpret_cast<uint64_t*>(const_cast<WeightType*>(&weights_[j * kHalfDimensions]));
			for (IndexType i = 0; i < kHalfDimensions * sizeof(WeightType) / sizeof(uint64_t);
					i += di)
				order_fn(&w[i]);
		}
#endif
	}

	inline void scale_weights(bool read) const {
		for (usize j = 0; j < kWeightRows; ++j)
		{
			WeightType* w = const_cast<WeightType*>(&weights_[j * kHalfDimensions]);
			for (IndexType i = 0; i < kHalfDimensions; ++i)
				w[i] = read ? w[i] * 2 : w[i] / 2;
		}

		BiasType* b = const_cast<BiasType*>(biases_);
		for (IndexType i = 0; i < kHalfDimensions; ++i)
			b[i] = read ? b[i] * 2 : b[i] / 2;
	}

#if defined(NNUE_FT_PACKED8)
	// The signed low byte stores half the already-scaled weight. Only values
	// outside [-128,127] need a (position, residual) correction. The first half
	// of weights_ holds bytes; its second half holds correction records.
	// Allocation size stays unchanged; the frequently read weight data is halved.
	struct Sparse8Correction {
		u16 position;
		i16 residual;
	};
	static_assert(sizeof(Sparse8Correction) == 4);
	// Packed rows and SIMD tiles use the actual FT width; only correction positions are u16.
	// 重みの列とSIMDタイルはFT幅に追従する。補正位置がu16に収まることだけを確認する。
	static_assert(kHalfDimensions - 1 <= std::numeric_limits<u16>::max(),
	              "NNUE_FT_SPARSE8 correction positions must fit in u16");
	static constexpr usize kSparse8Bytes = usize(kHalfDimensions) * kInputDimensions;

	void prepare_sparse8_weights() {
		usize count = 0;
		for (usize i = 0; i < kSparse8Bytes; ++i) {
			const int value = weights_[i] / 2;
			count += value < -128 || value > 127;
		}
		// Check before overwriting any int16 weights. Keep outliers below
		// 1/1024 to bound scalar fixups (also well within the available space).
		// Other models retain the original implementation and file format.
		if (count > kSparse8Bytes / 1024)
			return;
		std::vector<Sparse8Correction> corrections;
		corrections.reserve(count);
		auto* packed = reinterpret_cast<i8*>(weights_);
		for (IndexType i = 0; i < kInputDimensions; ++i) {
			sparse8_offsets_[i] = static_cast<u32>(corrections.size());
			for (IndexType j = 0; j < kHalfDimensions; ++j) {
				const int value = weights_[usize(i) * kHalfDimensions + j];
				const auto base = static_cast<i8>(value / 2);
				// Forward packing cannot overwrite the next unread int16.
				packed[usize(i) * kHalfDimensions + j] = base;
				const int residual = value - int(base) * 2;
				if (residual)
					corrections.push_back({u16(j), i16(residual)});
			}
		}
		sparse8_offsets_[kInputDimensions] = static_cast<u32>(corrections.size());
		if (!corrections.empty())
			std::memcpy(packed + kSparse8Bytes, corrections.data(), corrections.size() * sizeof(Sparse8Correction));
		sparse8_enabled_ = true;
	}

#if !defined(NO_PREFETCH)
	// 実際に加減算する列の先頭だけを先読みする。列全体には命令を発行しない。
	void prefetch_sparse8_columns(const Features::IndexList& indices) const {
		const auto* base = reinterpret_cast<const i8*>(weights_);
		for (const auto index : indices)
			_mm_prefetch(reinterpret_cast<const char*>(base + usize(kHalfDimensions) * index), _MM_HINT_T2);
	}
#endif

	void apply_sparse8_corrections(BiasType* destination, IndexType index, int sign) const {
		const auto* bytes = reinterpret_cast<const unsigned char*>(weights_) + kSparse8Bytes;
		for (auto i = sparse8_offsets_[index]; i < sparse8_offsets_[index + 1]; ++i) {
			Sparse8Correction item;
			// memcpy avoids aliasing/lifetime assumptions about the int16 storage.
			std::memcpy(&item, bytes + usize(i) * sizeof(item), sizeof(item));
			destination[item.position] += sign * item.residual;
		}
	}

	template <bool Add>
	void change_sparse8_tile(vec_t* acc, IndexType index, IndexType offset) const {
		// A final callback after the SIMD pass applies the sparse corrections
		// directly to the destination, once per column rather than once per tile.
		if (offset == kHalfDimensions) {
			apply_sparse8_corrections(reinterpret_cast<BiasType*>(acc), index, Add ? 1 : -1);
			return;
		}
		const auto* packed = reinterpret_cast<const i8*>(weights_) + usize(kHalfDimensions) * index + offset;
		for (IndexType k = 0; k < kTileRegs; ++k) {
			const auto w = _mm512_slli_epi16(_mm512_cvtepi8_epi16(
				_mm256_load_si256(reinterpret_cast<const __m256i*>(packed + k * 32))), 1);
			if constexpr (Add) acc[k] = vec_add_16(acc[k], w);
			else acc[k] = vec_sub_16(acc[k], w);
		}
	}
#endif

#if defined(VECTOR)
	// 変更された各特徴量ごとにaccumulator全体を読み書きするのを避けるため、
	// SIMDレジスタに収まるタイル単位で差分をまとめて適用する。
	static constexpr IndexType kVectorHeight = sizeof(vec_t) / sizeof(BiasType);
	static_assert(kHalfDimensions % kVectorHeight == 0, "kVectorHeight must divide kHalfDimensions");
	static constexpr IndexType kNumVectorChunks = kHalfDimensions / kVectorHeight;
	static constexpr IndexType kTileRegs = [] {
		IndexType regs = std::min(kNumRegs, kNumVectorChunks);
		while (kNumVectorChunks % regs != 0)
			--regs;
		return regs;
	}();
	static constexpr IndexType kTileHeight = kTileRegs * kVectorHeight;

#if defined(NNUE_FT_SPECIALIZED) || defined(NNUE_FT_PACKED8)
	template <IndexType Removed, IndexType Added, bool Packed>
	void update_accumulator_fixed(const BiasType* source, BiasType* destination,
	                              const Features::IndexList& removed,
	                              const Features::IndexList& added) const {
#if defined(NNUE_FT_PACKED8)
		if constexpr (Packed) {
			for (IndexType offset = 0; offset < kHalfDimensions; offset += kTileHeight) {
				vec_t acc[kTileRegs];
				for (IndexType k = 0; k < kTileRegs; ++k)
					acc[k] = vec_load(reinterpret_cast<const vec_t*>(source + offset) + k);
				for (IndexType n = 0; n < Removed; ++n)
					change_sparse8_tile<false>(acc, removed[n], offset);
				for (IndexType n = 0; n < Added; ++n)
					change_sparse8_tile<true>(acc, added[n], offset);
				for (IndexType k = 0; k < kTileRegs; ++k)
					vec_store(reinterpret_cast<vec_t*>(destination + offset) + k, acc[k]);
			}
			for (IndexType n = 0; n < Removed; ++n)
				apply_sparse8_corrections(destination, removed[n], -1);
			for (IndexType n = 0; n < Added; ++n)
				apply_sparse8_corrections(destination, added[n], 1);
			return;
		}
#endif
		const WeightType* remove_columns[Removed];
		const WeightType* add_columns[Added];
		for (IndexType n = 0; n < Removed; ++n)
			remove_columns[n] = weights_ + kHalfDimensions * removed[n];
		for (IndexType n = 0; n < Added; ++n)
			add_columns[n] = weights_ + kHalfDimensions * added[n];
		for (IndexType offset = 0; offset < kHalfDimensions; offset += kTileHeight) {
			vec_t acc[kTileRegs];
			const auto* src = reinterpret_cast<const vec_t*>(source + offset);
			for (IndexType k = 0; k < kTileRegs; ++k)
				acc[k] = vec_load(src + k);
			for (IndexType n = 0; n < Removed; ++n) {
				const auto* column = reinterpret_cast<const vec_t*>(remove_columns[n] + offset);
				for (IndexType k = 0; k < kTileRegs; ++k)
					acc[k] = vec_sub_16(acc[k], vec_load(column + k));
			}
			for (IndexType n = 0; n < Added; ++n) {
				const auto* column = reinterpret_cast<const vec_t*>(add_columns[n] + offset);
				for (IndexType k = 0; k < kTileRegs; ++k)
					acc[k] = vec_add_16(acc[k], vec_load(column + k));
			}
			auto* dst = reinterpret_cast<vec_t*>(destination + offset);
			for (IndexType k = 0; k < kTileRegs; ++k)
				vec_store(dst + k, acc[k]);
		}
	}
#endif

	template <bool Packed, typename ApplyChanges>
	void update_accumulator_tiled(
		const BiasType* source, BiasType* destination,
		ApplyChanges apply_changes) const {
		for (IndexType tile_offset = 0; tile_offset < kHalfDimensions; tile_offset += kTileHeight) {
			vec_t acc[kTileRegs];

			if (source) {
				const auto* source_tile = reinterpret_cast<const vec_t*>(source + tile_offset);
				for (IndexType k = 0; k < kTileRegs; ++k)
					acc[k] = vec_load(source_tile + k);
			} else {
				for (IndexType k = 0; k < kTileRegs; ++k)
					acc[k] = vec_zero();
			}

			apply_changes(acc, tile_offset);

			auto* destination_tile = reinterpret_cast<vec_t*>(destination + tile_offset);
			for (IndexType k = 0; k < kTileRegs; ++k)
				vec_store(destination_tile + k, acc[k]);
		}

#if defined(NNUE_FT_PACKED8)
		if constexpr (Packed)
			apply_changes(reinterpret_cast<vec_t*>(destination), kHalfDimensions);
#endif
	}

	template <bool Packed = false>
	void add_weight_to_tile(vec_t* acc, IndexType index, IndexType tile_offset) const {
#if defined(NNUE_FT_PACKED8)
		if constexpr (Packed) {
			change_sparse8_tile<true>(acc, index, tile_offset);
			return;
		}
#endif

		const auto* column = reinterpret_cast<const vec_t*>(
			&weights_[kHalfDimensions * index + tile_offset]);
		for (IndexType k = 0; k < kTileRegs; ++k)
			acc[k] = vec_add_16(acc[k], vec_load(column + k));
	}

	template <bool Packed = false>
	void sub_weight_from_tile(vec_t* acc, IndexType index, IndexType tile_offset) const {
#if defined(NNUE_FT_PACKED8)
		if constexpr (Packed) {
			change_sparse8_tile<false>(acc, index, tile_offset);
			return;
		}
#endif

		const auto* column = reinterpret_cast<const vec_t*>(
			&weights_[kHalfDimensions * index + tile_offset]);
		for (IndexType k = 0; k < kTileRegs; ++k)
			acc[k] = vec_sub_16(acc[k], vec_load(column + k));
	}
#endif

	// StockfishのAccumulatorCaches(Finny Tables)と同じ発想。
	// 王位置ごとにrefresh済みaccumulatorを持ち、次回はactive featureの差分だけを適用する。
#if defined(USE_FINNY_TABLES)
	static constexpr bool kUseFinnyTables = kHalfDimensions <= 4096;

	struct alignas(kCacheLineSize) FinnyEntry {
		BiasType accumulation[kHalfDimensions];
		Features::IndexList active_indices;
		bool initialized = false;
	};

	struct FinnyCache {
		using TriggerEntries = std::array<std::array<FinnyEntry, SQ_NB>, COLOR_NB>;

		const FeatureTransformer* owner = nullptr;
		std::uint64_t generation = 0;
		std::array<TriggerEntries, kRefreshTriggers.size()> entries;

		void reset(const FeatureTransformer* new_owner, std::uint64_t new_generation) {
			owner = new_owner;
			generation = new_generation;
			for (auto& trigger_entries : entries)
				for (auto& perspective_entries : trigger_entries)
					for (auto& entry : perspective_entries)
						entry.initialized = false;
		}
	};

	FinnyCache& finny_cache() const {
		static thread_local LargePagePtr<FinnyCache> cache;
		if (!cache)
			cache = make_unique_large_page<FinnyCache>();
		if (cache->owner != this || cache->generation != finny_generation_)
			cache->reset(this, finny_generation_);
		return *cache;
	}

	static Square finny_bucket_square(
		const Position& pos, Features::TriggerEvent trigger, Color perspective) {
		switch (trigger) {
		case Features::TriggerEvent::kFriendKingMoved:
			return pos.square<KING>(perspective);
		case Features::TriggerEvent::kEnemyKingMoved:
			return pos.square<KING>(~perspective);
		case Features::TriggerEvent::kAnyKingMoved:
			return pos.square<KING>(perspective);
		default:
			return SQ_ZERO;
		}
	}

#if defined(NNUE_FINNY_CANCEL)
	static void cancel_common_indices(Features::IndexList& removed, Features::IndexList& added) {
		if (removed.size() < 2 || added.size() < 2)
			return;
		// Multiset difference: preserve repeated features (e.g. missing pieces).
		std::sort(removed.begin(), removed.end());
		std::sort(added.begin(), added.end());
		usize r = 0, a = 0, r_out = 0, a_out = 0;
		while (r < removed.size() && a < added.size()) {
			if (removed[r] == added[a]) { ++r; ++a; }
			else if (removed[r] < added[a]) removed[r_out++] = removed[r++];
			else added[a_out++] = added[a++];
		}
		while (r < removed.size()) removed[r_out++] = removed[r++];
		while (a < added.size()) added[a_out++] = added[a++];
		removed.resize(r_out);
		added.resize(a_out);
	}
#endif

	static void make_index_diff(
		const Features::IndexList& old_active,
		const Features::IndexList& new_active,
		Features::IndexList& removed,
		Features::IndexList& added) {
		if (old_active.size() == new_active.size()) {
			for (usize i = 0; i < old_active.size(); ++i) {
				if (old_active[i] == new_active[i])
					continue;
				removed.push_back(old_active[i]);
				added.push_back(new_active[i]);
			}
#if defined(NNUE_FINNY_CANCEL)
			cancel_common_indices(removed, added);
#endif
			return;
		}

		bool old_matched[RawFeatures::kMaxActiveDimensions] = {};
		bool new_matched[RawFeatures::kMaxActiveDimensions] = {};

		for (usize oi = 0; oi < old_active.size(); ++oi) {
			for (usize ni = 0; ni < new_active.size(); ++ni) {
				if (!new_matched[ni] && old_active[oi] == new_active[ni]) {
					old_matched[oi] = true;
					new_matched[ni] = true;
					break;
				}
			}
		}

		for (usize oi = 0; oi < old_active.size(); ++oi)
			if (!old_matched[oi])
				removed.push_back(old_active[oi]);
		for (usize ni = 0; ni < new_active.size(); ++ni)
			if (!new_matched[ni])
				added.push_back(new_active[ni]);
	}

	static void copy_index_list(
		Features::IndexList& destination,
		const Features::IndexList& source) {
		destination.resize(source.size());
		for (usize i = 0; i < source.size(); ++i)
			destination[i] = source[i];
	}
#endif

	template <bool Packed = false>
	void refresh_accumulator_from_scratch(
		BiasType* current, const Features::IndexList& active_indices, IndexType trigger_index) const {
#if defined(VECTOR)
		const auto* source = trigger_index == 0 ? biases_ : nullptr;
		update_accumulator_tiled<Packed>(
			source, current,
			[&](vec_t* acc, IndexType tile_offset) {
				for (const auto index : active_indices)
					add_weight_to_tile<Packed>(acc, index, tile_offset);
			});
#else
		if (trigger_index == 0)
			std::memcpy(current, biases_, kHalfDimensions * sizeof(BiasType));
		else
			std::memset(current, 0, kHalfDimensions * sizeof(BiasType));

		for (const auto index : active_indices) {
			const IndexType offset = kHalfDimensions * index;
			for (IndexType j = 0; j < kHalfDimensions; ++j)
				current[j] += weights_[offset + j];
		}
#endif
	}

#if defined(USE_FINNY_TABLES)
#if defined(VECTOR)
	template <bool Packed, typename ApplyChanges>
	void update_accumulator_tiled_to_two(
		const BiasType* source, BiasType* destination0, BiasType* destination1,
		ApplyChanges apply_changes) const {
		for (IndexType tile_offset = 0; tile_offset < kHalfDimensions; tile_offset += kTileHeight) {
			vec_t acc[kTileRegs];

			if (source) {
				const auto* source_tile = reinterpret_cast<const vec_t*>(source + tile_offset);
				for (IndexType k = 0; k < kTileRegs; ++k)
					acc[k] = vec_load(source_tile + k);
			} else {
				for (IndexType k = 0; k < kTileRegs; ++k)
					acc[k] = vec_zero();
			}

			apply_changes(acc, tile_offset);

			auto* destination0_tile = reinterpret_cast<vec_t*>(destination0 + tile_offset);
			auto* destination1_tile = reinterpret_cast<vec_t*>(destination1 + tile_offset);
			for (IndexType k = 0; k < kTileRegs; ++k) {
				vec_store(destination0_tile + k, acc[k]);
				vec_store(destination1_tile + k, acc[k]);
			}
		}

#if defined(NNUE_FT_PACKED8)
		if constexpr (Packed) {
			apply_changes(reinterpret_cast<vec_t*>(destination0), kHalfDimensions);
			if (destination1 != destination0)
				apply_changes(reinterpret_cast<vec_t*>(destination1), kHalfDimensions);
		}
#endif
	}
#endif

	template <bool Packed = false>
	void refresh_accumulator_using_finny_entry(
		BiasType* current,
		FinnyEntry& entry,
		const Features::IndexList& active_indices,
		IndexType trigger_index) const {
		Features::IndexList removed_indices, added_indices;
		if (entry.initialized)
			make_index_diff(entry.active_indices, active_indices, removed_indices, added_indices);
		bool rebuild = !entry.initialized;
#if defined(USE_FINNY_RESET)
		// Avoid reading more weight columns than rebuilding from the bias.
		rebuild = rebuild || removed_indices.size() + added_indices.size() >= active_indices.size();
#endif

#if defined(NNUE_FT_PACKED8) && !defined(NO_PREFETCH)
		if constexpr (Packed) {
			if (rebuild)
				prefetch_sparse8_columns(active_indices);
			else {
				prefetch_sparse8_columns(removed_indices);
				prefetch_sparse8_columns(added_indices);
			}
		}
#endif
		if (rebuild) {
#if defined(VECTOR)
			const auto* source = trigger_index == 0 ? biases_ : nullptr;
			update_accumulator_tiled_to_two<Packed>(
				source, entry.accumulation, current,
				[&](vec_t* acc, IndexType tile_offset) {
					for (const auto index : active_indices)
						add_weight_to_tile<Packed>(acc, index, tile_offset);
				});
#else
			refresh_accumulator_from_scratch<Packed>(entry.accumulation, active_indices, trigger_index);
			std::memcpy(current, entry.accumulation, kHalfDimensions * sizeof(BiasType));
#endif
			copy_index_list(entry.active_indices, active_indices);
			entry.initialized = true;
		} else {
#if defined(VECTOR)
			update_accumulator_tiled_to_two<Packed>(
				entry.accumulation, entry.accumulation, current,
				[&](vec_t* acc, IndexType tile_offset) {
					for (const auto index : removed_indices)
						sub_weight_from_tile<Packed>(acc, index, tile_offset);
					for (const auto index : added_indices)
						add_weight_to_tile<Packed>(acc, index, tile_offset);
				});
#else
			for (const auto index : removed_indices) {
				const IndexType offset = kHalfDimensions * index;
				for (IndexType j = 0; j < kHalfDimensions; ++j)
					entry.accumulation[j] -= weights_[offset + j];
			}
			for (const auto index : added_indices) {
				const IndexType offset = kHalfDimensions * index;
				for (IndexType j = 0; j < kHalfDimensions; ++j)
					entry.accumulation[j] += weights_[offset + j];
			}
#endif
			copy_index_list(entry.active_indices, active_indices);
#if !defined(VECTOR)
			std::memcpy(current, entry.accumulation, kHalfDimensions * sizeof(BiasType));
#endif
		}
	}

	template <bool Packed = false>
	void refresh_accumulator_with_finny_cache(const Position& pos, AccumulatorState* state) const {
        state = resolve_state(pos, state);
		auto& cache = finny_cache();

		auto& accumulator = accumulator_of(state);
		for (IndexType i = 0; i < kRefreshTriggers.size(); ++i) {
			Features::IndexList active_indices[2];
			const auto trigger = kRefreshTriggers[i];
			RawFeatures::AppendActiveIndices(pos, trigger, active_indices);
			for (int c = 0; c < COLOR_NB; ++c) {
				const Color perspective = static_cast<Color>(c);
				const Square bucket = finny_bucket_square(pos, trigger, perspective);
				auto& entry = cache.entries[i][perspective][bucket];
				refresh_accumulator_using_finny_entry<Packed>(
					accumulator.accumulation[perspective][i], entry,
					active_indices[perspective], i);
#if defined(NNUE_THREAT_FEATURES) && defined(NNUE_THREAT_INCR)
				if (i == 0) {
					ThreatIndexList tactive;
					append_threat_active(pos, perspective, tactive);
					add_threat_rows(accumulator.accumulation[perspective][i], tactive);
				}
#endif
			}
		}

		accumulator.computed_accumulation = true;
		invalidate_score(accumulator);
	}
#endif

	// Calculate cumulative value without using difference calculation
	// 差分計算を用いずに累積値を計算する
	template <bool Packed = false>
	void refresh_accumulator(const Position& pos, AccumulatorState* state) const {
        state = resolve_state(pos, state);
#if defined(USE_FINNY_TABLES)
		if constexpr (kUseFinnyTables) {
			refresh_accumulator_with_finny_cache<Packed>(pos, state);
			return;
		}
#endif

		auto& accumulator = accumulator_of(state);
		for (IndexType i = 0; i < kRefreshTriggers.size(); ++i) {
			Features::IndexList active_indices[2];
			RawFeatures::AppendActiveIndices(pos, kRefreshTriggers[i], active_indices);
			for (int c = 0; c < COLOR_NB; ++c) {
				const Color perspective = static_cast<Color>(c);
#if defined(VECTOR)
				auto* current = accumulator.accumulation[perspective][i];
				refresh_accumulator_from_scratch<Packed>(current, active_indices[perspective], i);
#if defined(NNUE_THREAT_FEATURES) && defined(NNUE_THREAT_INCR)
				if (i == 0) {
					ThreatIndexList tactive;
					append_threat_active(pos, perspective, tactive);
					add_threat_rows(current, tactive);
				}
#endif
#else
				refresh_accumulator_from_scratch<Packed>(
					accumulator.accumulation[perspective][i], active_indices[perspective], i);
#endif
			}
		}

		accumulator.computed_accumulation = true;
		// Stockfishでは fc27d15(2020-09-07) にcomputed_scoreが排除されているので確認
		invalidate_score(accumulator);
	}

	// Calculate cumulative value using difference calculation
	// 差分計算を用いて累積値を計算する
	template <bool Packed = false>
	void update_accumulator(const Position& pos, AccumulatorState* state) const {
        state = resolve_state(pos, state);
		const auto& prev_accumulator = accumulator_of(state->previous);
		auto&      accumulator      = accumulator_of(state);
		for (IndexType i = 0; i < kRefreshTriggers.size(); ++i) {
			Features::IndexList removed_indices[2], added_indices[2];
			bool                reset[2]{};
			RawFeatures::AppendChangedIndices(pos, kRefreshTriggers[i], removed_indices, added_indices, reset, state->dirtyPiece);
#if defined(NNUE_FT_PACKED8) && !defined(NO_PREFETCH)
			if constexpr (Packed) {
				for (int c = 0; c < COLOR_NB; ++c) {
					if (!reset[c]) {
						prefetch_sparse8_columns(removed_indices[c]);
						prefetch_sparse8_columns(added_indices[c]);
					}
				}
			}
#endif

			for (int c = 0; c < COLOR_NB; ++c) {
				const Color perspective = static_cast<Color>(c);
#if defined(USE_FINNY_TABLES) && defined(USE_FINNY_RESET)
				if constexpr (kUseFinnyTables) {
					if (reset[perspective]) {
						auto& cache = finny_cache();
						const auto bucket = finny_bucket_square(pos, kRefreshTriggers[i], perspective);
						auto& entry = cache.entries[i][perspective][bucket];
						// On reset, added_indices contains every active feature.
						// The other perspective keeps its ordinary incremental update.
						refresh_accumulator_using_finny_entry<Packed>(
							accumulator.accumulation[perspective][i], entry,
							added_indices[perspective], i);
#if defined(NNUE_THREAT_FEATURES) && defined(NNUE_THREAT_INCR)
						if (i == 0) {
							ThreatIndexList tactive;
							append_threat_active(pos, perspective, tactive);
							add_threat_rows(accumulator.accumulation[perspective][i], tactive);
						}
#endif
						continue;
					}
				}
#endif
#if defined(NNUE_THREAT_FEATURES) && defined(NNUE_THREAT_INCR)
				ThreatIndexList tremoved, tadded;
				if (i == 0) {
					if (reset[perspective]) append_threat_active(pos, perspective, tadded);
					else append_threat_changes(pos, perspective, state->dirtyThreats, tremoved, tadded);
				}
				const bool has_threat = tremoved.size() + tadded.size() != 0;
#else
				constexpr bool has_threat = false;
#endif
#if defined(VECTOR)
				auto* current = accumulator.accumulation[perspective][i];
				if (reset[perspective]) {
					const auto* source = i == 0 ? biases_ : nullptr;
					update_accumulator_tiled<Packed>(
						source, current,
						[&](vec_t* acc, IndexType tile_offset) {
							for (const auto index : added_indices[perspective])
								add_weight_to_tile<Packed>(acc, index, tile_offset);
#if defined(NNUE_THREAT_FEATURES) && defined(NNUE_THREAT_INCR)
							for (const auto index : tadded) add_weight_to_tile<Packed>(acc, index, tile_offset);
#endif
						});
				} else if (has_threat) {
#if defined(NNUE_THREAT_FEATURES) && defined(NNUE_THREAT_INCR)
					update_accumulator_tiled<Packed>(
						prev_accumulator.accumulation[perspective][i], current,
						[&](vec_t* acc, IndexType tile_offset) {
							for (const auto index : removed_indices[perspective])
								sub_weight_from_tile<Packed>(acc, index, tile_offset);
							for (const auto index : added_indices[perspective])
								add_weight_to_tile<Packed>(acc, index, tile_offset);
							for (const auto index : tremoved) sub_weight_from_tile<Packed>(acc, index, tile_offset);
							for (const auto index : tadded) add_weight_to_tile<Packed>(acc, index, tile_offset);
						});
#endif
				} else {
#if defined(NNUE_FT_SPECIALIZED) || defined(NNUE_FT_PACKED8)
#if defined(NNUE_FT_PACKED8) && !defined(NNUE_FT_SPECIALIZED)
					if constexpr (Packed) {
#endif
					const auto& removed = removed_indices[perspective];
					const auto& added = added_indices[perspective];
					const auto* source = prev_accumulator.accumulation[perspective][i];
					if (removed.size() == 1 && added.size() == 1) {
						update_accumulator_fixed<1, 1, Packed>(source, current, removed, added);
						continue;
					}
					if (removed.size() == 2 && added.size() == 2) {
						update_accumulator_fixed<2, 2, Packed>(source, current, removed, added);
						continue;
					}
#if defined(NNUE_FT_PACKED8) && !defined(NNUE_FT_SPECIALIZED)
					}
#endif
#endif
					update_accumulator_tiled<Packed>(
						prev_accumulator.accumulation[perspective][i],
						current,
						[&](vec_t* acc, IndexType tile_offset) {
							for (const auto index : removed_indices[perspective])
								sub_weight_from_tile<Packed>(acc, index, tile_offset);
							for (const auto index : added_indices[perspective])
								add_weight_to_tile<Packed>(acc, index, tile_offset);
						});
				}
#else
				if (reset[perspective]) {
					if (i == 0) {
						std::memcpy(accumulator.accumulation[perspective][i], biases_,
						            kHalfDimensions * sizeof(BiasType));
					} else {
						std::memset(accumulator.accumulation[perspective][i], 0, kHalfDimensions * sizeof(BiasType));
					}
				} else {
					// Difference calculation for the feature amount changed from 1 to 0
					// 1から0に変化した特徴量に関する差分計算
					std::memcpy(accumulator.accumulation[perspective][i], prev_accumulator.accumulation[perspective][i],
					            kHalfDimensions * sizeof(BiasType));
					for (const auto index : removed_indices[perspective]) {
						const IndexType offset = kHalfDimensions * index;
						for (IndexType j = 0; j < kHalfDimensions; ++j) {
							accumulator.accumulation[perspective][i][j] -= weights_[offset + j];
						}
					}
				}
				// Difference calculation for features that changed from 0 to 1
				// 0から1に変化した特徴量に関する差分計算
				for (const auto index : added_indices[perspective]) {
					const IndexType offset = kHalfDimensions * index;
					for (IndexType j = 0; j < kHalfDimensions; ++j) {
							accumulator.accumulation[perspective][i][j] += weights_[offset + j];
					}
				}
#endif
			}
		}

		accumulator.computed_accumulation = true;
		// Stockfishでは fc27d15(2020-09-07) にcomputed_scoreが排除されているので確認
		invalidate_score(accumulator);
	}

	// parameter type
	// パラメータの型

	// parameter
	// パラメータ
	alignas(kCacheLineSize) BiasType biases_[kHalfDimensions];
	alignas(kCacheLineSize) WeightType weights_[kHalfDimensions * kWeightRows];
#if defined(NNUE_THREAT_FEATURES)
	// 利きの組のスレッドごとの記憶を無効にするための世代 (重みを読むたびに増やす。0 は未使用)
	u32 threat_generation_ = 0;
	bool threat8_ = false;
#if defined(NNUE_THREAT_PAIR8)
	// [BulletOu ENG-SPD PAIR8] 利きの組の 8 ビットの行の詰めた写し: 1 行 = 両半分の幅 K/2 ずつ (計 K バイト)、
	// 32 バイトの塊ごとに 64 ビット単位で (0,2,1,3) に並べ替えてある (unpack + maddubs で自然な順の和になる)。Transform の融合の経路だけが読む。
	static constexpr IndexType kThreatC8Half = IndexType(NNUE_THREAT_WIDTH) / 2;
	static constexpr IndexType kThreatC8Stride = 2 * kThreatC8Half;
	// [BulletOu ENG-SPD] 写しを別に確保すると、ポインタの値がプロセスごとに違うので重み全体の中身のハッシュが変わり、
	// 16 本同時でネットが共有メモリで共有されなくなる (12-04 の 16 本同時の計測で −4% ほど)。そこで元の行の場所でその場で詰める。
	// 行 r の詰めた先 (r × K) は元の場所 (r × kHalfDimensions) より前なので、前から順に一時の領域を介して書けば読む前に壊さない。
	// 詰めた後は threat_row8() の形 (自然な順・1 行 kHalfDimensions バイト) で読む経路 (書き出し・REFRESH なしの差分) は使えない。
#if !(defined(NNUE_THREAT_REFRESH) && defined(NNUE_THREAT_FUSED_ROWS))
#error "NNUE_THREAT_PAIR8 は NNUE_THREAT_REFRESH と NNUE_THREAT_FUSED_ROWS が要る (詰めた行を読むのは融合の経路だけ)"
#endif
	bool threat8c_ = false;
	const i8* threat8c_base() const { return threat_row8(0); }
	void build_threat8c() {
		threat8c_ = false;
		if (!threat8_ || kThreatRanges != 2) return;
		i8* base = const_cast<i8*>(threat_row8(0));
		alignas(64) i8 tmp[kThreatC8Stride];
		for (u32 r = 0; r < kThreatDimensions; ++r) {
			const i8* src = base + usize(kHalfDimensions) * r;
			for (int h = 0; h < 2; ++h) {
				const i8* sh = src + (h ? kHalfDimensions / 2 : 0);
				i8* dh = tmp + h * kThreatC8Half;
				for (IndexType b = 0; b < kThreatC8Half; b += 32) {
					static constexpr int q[4] = { 0, 2, 1, 3 };
					for (int k = 0; k < 4; ++k) std::memcpy(dh + b + 8 * k, sh + b + 8 * q[k], 8);
				}
			}
			std::memcpy(base + usize(kThreatC8Stride) * r, tmp, kThreatC8Stride);
		}
		threat8c_ = true;
	}
#endif
#endif
#if defined(NNUE_FT_PACKED8)
	u32 sparse8_offsets_[kInputDimensions + 1];
	bool sparse8_enabled_ = false;
#endif

#if defined(USE_FINNY_TABLES)
	std::uint64_t finny_generation_ = 0;
#endif
};

} // namespace Eval::NNUE
} // namespace YaneuraOu

#endif  // (defined(EVAL_NNUE) || defined(EVAL_SFNN))

#if defined(NNUE_FT_PACKED8)
#undef NNUE_FT_PACKED8
#endif

#endif  // #ifndef NNUE_FEATURE_TRANSFORMER_H_INCLUDED
