#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace vibra::portable {

// One of the two count series in a native-shaped histH callback document.
// The caller owns counts and supplies x_max_a and c_fps; this writer does not
// infer x_max_a or generate counts from another signal.
struct HisthXmlBlockInput {
    const float* counts = nullptr;
    float c_fps = 0.0f;
    std::int32_t x_max_a = 0;

    // Both fields are read, not retained. When the block is non-null and the
    // series is valid, the emitted order is N_B0 (id=1), then F_B0 (id=2).
    static constexpr std::size_t bin_count = 256;
};

struct HisthXmlDocumentInput {
    // These fields are caller-supplied metadata, not a measurement clock.
    // They must be nonempty printable ASCII; XML text characters are escaped.
    std::string_view version;
    std::string_view start_date;
    std::string_view end_date;
    float measurement_fps = 0.0f;
    HisthXmlBlockInput n_b0;
    HisthXmlBlockInput f_b0;
};

// One measured alignment stratum. Both count arrays are owned by the caller
// and are independent: this interface never copies ALIGNED counts into the
// UNALIGNED section or vice versa.
struct HisthXmlCategoryInput {
    HisthXmlBlockInput n_b0;
    HisthXmlBlockInput f_b0;
};

struct HisthXmlCategoriesDocumentInput {
    std::string_view version;
    std::string_view start_date;
    std::string_view end_date;
    float measurement_fps = 0.0f;
    HisthXmlCategoryInput aligned;
    HisthXmlCategoryInput unaligned;
};

// Format one complete histH-shaped XML document using the recovered binary32
// weighted statistics of each supplied nonzero 256-bin count series. The
// ALIGNED and UNALIGNED sections repeat those same counts in interleaved
// (h=0,n=0), (h=1,n=0), (h=0,n=1), ... order. All numeric values use six
// fractional digits and the document has CRLF line endings and the native
// trailing CRLF, so concatenating independently generated documents has the
// same framing as the observed native callback stream.
//
// This is a formatting/statistics leaf, not an upstream histogram producer
// and not an assertion that a document is a vendor final-output file. Invalid
// input, including zero mass, non-finite values, empty/non-ASCII metadata or
// a null count pointer, returns false and leaves output unchanged. Allocation
// failure may throw std::bad_alloc from the output string operations.
bool format_histh_xml_document(const HisthXmlDocumentInput& input,
                               std::string& output);

// Category-preserving form of the same native-shaped document. Each section
// serializes its own supplied counts. Because the observed wire layout has
// only one N block and one F block, their headers summarize the ALIGNED
// stratum; UNALIGNED mass and its statistics belong to the separate
// measurement-provenance artifact. Every supplied category must have valid,
// nonzero mass. The legacy function above remains the explicit same-input
// repeat form used by its historical formatting vectors.
bool format_histh_xml_categories_document(
    const HisthXmlCategoriesDocumentInput& input, std::string& output);

}  // namespace vibra::portable
