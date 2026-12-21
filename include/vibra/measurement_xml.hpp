#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace vibra::portable {

// One observed measurement-factor row. The caller supplies already-computed
// binary32 values; this writer does not derive statistics from these fields.
struct MeasurementFactorInput {
    std::string_view title;
    float mean = 0.0f;
    float sigma = 0.0f;
    float vi = 0.0f;
    float b_min = 0.0f;
    float c_min = 0.0f;
    float b_max = 0.0f;
    float c_max = 0.0f;
    // Empty selects the observed-49-title profile (all titles only). A
    // nonempty id selects observed-50-id and must be present on every row.
    std::string_view id;
};

struct PrimaryMeasurementXmlInput {
    // Each pointer addresses item_count rows. The groups are emitted in the
    // order M, M1, M2. All three groups must use the same observed profile.
    const MeasurementFactorInput* m_items = nullptr;
    const MeasurementFactorInput* m1_items = nullptr;
    const MeasurementFactorInput* m2_items = nullptr;
    std::size_t item_count = 0;
};

// Format a complete minimal measurement XML document with a stat root and
// only the three primary groups M, M1, M2. All seven numeric fields use the
// native observed 16-fractional-digit fixed format, including signed zero;
// the title and optional id are escaped element text. The supplied row order
// and duplicate ids are retained. The observed-49-title profile has 49 rows
// without id; observed-50-id has 50 rows each with a nonempty id. Empty title
// is allowed. Text fields must contain printable ASCII only and finite floats
// are required. On invalid input output is unchanged; allocation failure may
// throw std::bad_alloc from std::string operations.
//
// This is a formatting leaf, not a measurement producer. Other native stat
// sections (FH/FT/statX/log/etc.) are deliberately not synthesized here.
bool format_primary_measurement_xml(const PrimaryMeasurementXmlInput& input,
                                    std::string& output);

}  // namespace vibra::portable
