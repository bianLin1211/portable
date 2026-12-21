#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace vibra::portable {

// An owned, tightly packed 24-bit BGR source frame: three bytes per pixel,
// rows top-to-bottom, with no row padding. This is the byte representation
// exchanged at the native SDK's AddImage / GetImgSrc boundary for the
// captured benchmark configuration. It is an input snapshot, not a claim
// that color conversion, temporal filtering or Aura construction is done.
class Bgr24Frame final {
public:
    // Owning value type. Copies own distinct pixel storage; moves transfer it
    // without allocating. A moved-from frame is valid only for destruction or
    // assignment from another frame.
    Bgr24Frame(const Bgr24Frame&) = default;
    Bgr24Frame(Bgr24Frame&&) noexcept = default;
    Bgr24Frame& operator=(const Bgr24Frame&) = default;
    Bgr24Frame& operator=(Bgr24Frame&&) noexcept = default;
    ~Bgr24Frame() = default;

    // Copies exactly width * height * 3 bytes. Returns nullopt for a null
    // source, a zero dimension, an overflowing geometry, or a byte count that
    // does not exactly describe the frame. May propagate std::bad_alloc.
    static std::optional<Bgr24Frame> copy(const std::uint8_t* pixels,
                                          std::size_t byte_count,
                                          std::uint32_t width,
                                          std::uint32_t height);

    std::uint32_t width() const noexcept { return width_; }
    std::uint32_t height() const noexcept { return height_; }
    std::size_t byte_count() const noexcept { return pixels_.size(); }
    const std::uint8_t* data() const noexcept { return pixels_.data(); }

private:
    Bgr24Frame(std::vector<std::uint8_t> pixels,
               std::uint32_t width, std::uint32_t height) noexcept;
    std::vector<std::uint8_t> pixels_;
    std::uint32_t width_;
    std::uint32_t height_;
};

// Convert one BGR24 frame to the native AddImage black/white image callback
// (SetCallbackOnImg8) representation, one byte per pixel in row-major order.
//
// Observed and verified V10 rule for each input pixel (B, G, R):
//     mono = max(G, floor(max(B, R) / 2))
// This is deliberately not a Rec.601/Rec.709 luminance formula. The result
// has the same width and height as the frame, no padding, and no rounding
// beyond the integer floor. May propagate std::bad_alloc.
std::vector<std::uint8_t> mono8_from_bgr24(const Bgr24Frame& frame);

// Native V10 1803872b0 path with an explicit byte mask. For each BGR24 pixel
// it computes the same mono value as mono8_from_bgr24, then stores
//     result[i] = mono[i] & mask[i].
// mask must describe exactly frame.width() * frame.height() bytes. A null
// mask or any length mismatch returns std::nullopt rather than guessing a
// stride or extending the mask. The mask is not clamped or interpreted as a
// colour/ROI specification here; only this byte-mask operation is reproduced.
// May propagate std::bad_alloc. An all-0xff mask reproduces mono8_from_bgr24.
std::optional<std::vector<std::uint8_t>> mono8_masked_from_bgr24(
    const Bgr24Frame& frame, const std::uint8_t* mask,
    std::size_t mask_size);

// Native V10 1803873e0, the already-mono8 byte-mask branch used for 8-bit
// AddImage input. Its AVX loop writes output[i] = mono8[i] & mask[i] for
// exactly the prefix whose length is count & ~31. Bytes after that prefix
// remain untouched in output; output must therefore have room for count
// bytes, not merely the prefix. On success bytes_written is the prefix length.
//
// The vendor routine advances by 32 bytes while rounding count with ~15.
// A count with bit 4 set therefore runs beyond that rounded end; such counts
// are outside this portable contract and return false. Counts with bit 4
// clear, including small counts and non-multiples of 32 with up to 15 tail
// bytes, are handled. Null pointers are rejected. On failure bytes_written
// is zero and output is not modified. This operation performs no color
// conversion and is not a complete 8-bit input-stage replacement.
bool mask_mono8_blocks32(const std::uint8_t* mono8,
                         const std::uint8_t* mask,
                         std::size_t count,
                         std::uint8_t* output,
                         std::size_t& bytes_written) noexcept;

// Native F1X-preparation intermediate observed in the engine's float image
// pool: widen each byte produced by mono8_from_bgr24 to IEEE-754 float32
// without rescaling, normalisation, or filtering. Values are therefore the
// original integer counts 0..255 represented as float, in row-major order.
//
// This is the raw float image passed to the native statistics routine, not
// a spectrum or a temporal/filtered image. It is a building block for the
// upstream pipeline; the default F1X statistics routine is implemented in
// f1x.hpp and consumes this representation directly.
// May propagate std::bad_alloc.
std::vector<float> mono_f32_from_bgr24(const Bgr24Frame& frame);

// Native V10 180387380, byte-to-float widening of an already-mono8 source.
// For each byte it writes the exactly represented binary32 value in [0,255]
// to the corresponding output element, without rescaling or filtering.
//
// The routine loads a dword global on entry, but this is a dead state read:
// the evolving xor register starts at zero and the loop's conditional move
// selects zero again on every iteration, so every input xor is a no-op. Direct
// native calls confirm that the source after the call equals the input.
//
// The observed native loop consumes one 32-bit word per iteration. This
// contract accepts only nonnegative counts divisible by four (including zero)
// that fit the routine's positive signed 32-bit count, and requires output
// capacity for count floats. source and output must not overlap. Captured
// native calls leave every source byte unchanged, so this portable helper is
// read-only with respect to source.
//
// Null pointers and unsupported counts return false with floats_written zero
// and output unchanged. On success floats_written equals count. This isolates
// this preparation step; it does not replace BGR colour handling, scaling or
// the downstream FFT.
bool widen_mono8_to_f32(const std::uint8_t* source,
                        std::size_t count,
                        float* output,
                        std::size_t& floats_written) noexcept;

// Native V10 180387430, conversion of a float32 buffer to the low 16-bit
// words of its packed signed-int32 conversions. The native loop handles eight
// floats per iteration with vcvtps2dq and stores each result's low word.
//
// For the observed default round-to-nearest-ties-to-even environment this
// portable helper performs that conversion without depending on the caller's
// floating-point rounding mode. It is NOT a saturating float-to-uint16 cast:
// an in-range signed result is stored modulo 2^16. Thus +1.0 becomes 1,
// -1.0 becomes 0xffff, +65536.0 becomes 0, and +65535.5 rounds to +65536 and
// then stores 0. Negative and positive halfway cases round to even. For
// example +1.5 -> 2, -1.5 -> -2 -> 0xfffe, +2.5 -> 2, -2.5 -> -2 -> 0xfffe.
// Values whose rounded result is outside the signed int32 range, as well as
// NaN and infinities, produce the x86 indefinite word 0x80000000, whose low
// word is zero. Signed zero and magnitudes below 0.5 also produce zero.
//
// count must be a nonnegative multiple of eight, including zero, no greater
// than the routine's positive signed 32-bit count. output has capacity for
// count uint16 words, and source and output must not overlap. Null pointers
// and unsupported counts return false with words_written zero and output
// unchanged. On success words_written equals count. The routine uses no
// allocation and is independent of the host byte order and FPU mode.
bool narrow_f32_to_u16_low16(const float* source,
                             std::size_t count,
                             std::uint16_t* output,
                             std::size_t& words_written) noexcept;

// Native V10 1803874d0, packed conversion of float32 values to signed int32.
// Under the observed default round-to-nearest, ties-to-even MXCSR setting,
// each eight-value block uses vcvtps2dq and stores all 32 result bits.  The
// portable helper uses integer binary32 bit operations and does not depend on
// the caller's floating-point rounding mode.  Finite values whose rounded
// result fits signed int32 are exact; ties go to an even integer.  NaN,
// infinities and out-of-range rounded values produce the x86 indefinite
// result 0x80000000.  That same bit pattern is also the valid result for
// -2147483648.0.  This is not a saturating integer cast and is unrelated to
// the low-16-bit narrowing helper above.
//
// count must be a nonnegative multiple of eight, including zero, no greater
// than 0x7fffffff.  source and output must not overlap, and output has
// capacity for count int32 values.  Invalid pointers or counts return false
// with integers_written zero and output unchanged.  On success
// integers_written equals count.
bool round_f32_to_i32_nearest_even(const float* source,
                                   std::size_t count,
                                   std::int32_t* output,
                                   std::size_t& integers_written) noexcept;

// Native V10 180387500, accumulation into a caller-owned 256-bin uint32
// histogram.  Its scalar loop reads a signed int16, clamps values greater than
// 255 to 255, and increments the existing selected dword.  The native routine
// does not reject negative samples and would index before the histogram;
// those inputs are outside this portable contract.  This helper accepts only
// nonnegative int16 samples (0..32767), mapping 0..254 to the same bins and
// saturating 255..32767 to bin 255.  The initial counts are preserved and
// incremented modulo 2^32.  It does not clear the histogram.
//
// count can be any value from zero through 0x7fffffff.  On success
// samples_counted equals count.  Null pointers, excessive counts or any
// negative sample return false with samples_counted zero and histogram
// completely unchanged: validation precedes all writes.  histogram has 256
// uint32 elements and must not overlap samples.  No allocation is performed.
bool accumulate_nonnegative_i16_histogram256(
    const std::int16_t* samples,
    std::size_t count,
    std::uint32_t* histogram,
    std::size_t& samples_counted) noexcept;

// Native V10 180387220, expansion of an already-mono8 byte buffer to
// interleaved three-byte triplets. For every source byte m at index i, writes
// output[3*i] = output[3*i+1] = output[3*i+2] = m. It performs no colour
// conversion, scaling, filtering, allocation, or readback: the arithmetic is
// just byte replication into the B, G and R storage positions (which are equal
// for a grey triplet). The native scalar loop stores three copies while
// advancing the source by one byte and the destination by three bytes.
//
// count must be from zero through 0x7fffffff and small enough that 3*count fits
// in size_t. The source must contain count readable bytes, output must have
// room for exactly 3*count bytes, and the two buffers must not overlap.
// Null pointers or unsupported counts return false with bytes_written zero and
// output unchanged. On success bytes_written equals 3*count.
bool replicate_mono8_to_bgr24(const std::uint8_t* mono8,
                              std::size_t count,
                              std::uint8_t* bgr24,
                              std::size_t& bytes_written) noexcept;

}  // namespace vibra::portable
