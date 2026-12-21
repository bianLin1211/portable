#include "vibra/derived.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace vibra::portable::derived {

namespace {

float binary32(double value) noexcept {
    return static_cast<float>(value);
}

// Each Add_FT_Data update casts the accumulated float to double, adds the
// next float widened to double, and stores the result as float again.
float add_binary32(float accumulated, float value) noexcept {
    return binary32(static_cast<double>(accumulated) +
                    static_cast<double>(value));
}

struct Binary32Summary {
    double minimum;
    double mean;
    double maximum;
};

Binary32Summary binary32_summary(const double* values, std::size_t count,
                                 float scale) noexcept {
    if (count == 0) return {0.0, 0.0, 0.0};
    float sum = binary32(values[0]);
    float minimum = sum;
    float maximum = sum;
    for (std::size_t i = 1; i < count; ++i) {
        const float value = binary32(values[i]);
        sum = add_binary32(sum, value);
        if (static_cast<double>(value) < static_cast<double>(minimum)) minimum = value;
        if (static_cast<double>(value) > static_cast<double>(maximum)) maximum = value;
    }
    const float mean = binary32(static_cast<double>(sum) /
                                static_cast<double>(count));
    return {static_cast<double>(binary32(static_cast<double>(minimum) * scale)),
            static_cast<double>(binary32(static_cast<double>(mean) * scale)),
            static_cast<double>(binary32(static_cast<double>(maximum) * scale))};
}

double mean_scaled_binary32(const double* values, std::size_t count,
                            float scale) noexcept {
    if (count == 0) return 0.0;
    float sum = binary32(values[0]);
    for (std::size_t i = 1; i < count; ++i) {
        sum = add_binary32(sum, binary32(values[i]));
    }
    const float mean = binary32(static_cast<double>(sum) /
                                static_cast<double>(count));
    return static_cast<double>(binary32(static_cast<double>(mean) * scale));
}

constexpr PsychFactorRangeEntry psych_factor_ranges[] = {
    {0, 20, 50},   // factor 0
    {1, 20, 40},   // factor 1
    {2, 15, 40},   // factor 2
    {3, 20, 50},   // factor 3
    {4, 40, 80},   // factor 4
    {5, 50, 80},   // factor 5
    {6, 20, 40},   // factor 6
    {7, 50, 80},   // factor 7
    {8, 15, 25},   // factor 8
    {9, 10, 50},   // factor 9
    {10, 20, 50},  // factor 10
    {11, 30, 60},  // factor 11
};

static_assert(sizeof(psych_factor_ranges) / sizeof(psych_factor_ranges[0]) ==
                  psych_factor_range_entry_count,
              "psych factor range table size changed");

}  // namespace

double mean_information(const double* i1, std::size_t count) noexcept {
    return mean_scaled_binary32(i1, count, 100.0f);
}

double mean_energy(const double* e1, std::size_t count) noexcept {
    return mean_scaled_binary32(e1, count, 10.0f);
}

InformationEnergy information_energy(const double* i1, const double* e1,
                                     std::size_t count) noexcept {
    return {mean_information(i1, count), mean_energy(e1, count)};
}

IEChangeSummary ie_change_summary(const double* i1, const double* e1,
                                  std::size_t count) noexcept {
    const auto information = binary32_summary(i1, count, 100.0f);
    const auto energy = binary32_summary(e1, count, 10.0f);
    return {{information.minimum, information.mean, information.maximum},
            {energy.minimum, energy.mean, energy.maximum}};
}

IEChangeSummaryDisplay ie_change_summary_display(
    const IEChangeSummary& stored_summary) noexcept {
    // Draw_IE_Change formats the six already-stored scaled float fields with
    // "%0.1f". Its default conversion rounds exact halfway cases to even.
    const auto round_one = [](double stored) noexcept {
        return std::nearbyint(stored * 10.0) / 10.0;
    };
    return {{round_one(stored_summary.information.minimum),
             round_one(stored_summary.information.mean),
             round_one(stored_summary.information.maximum)},
            {round_one(stored_summary.energy.minimum),
             round_one(stored_summary.energy.mean),
             round_one(stored_summary.energy.maximum)}};
}

BrainFatigueSeriesDisplay brain_fatigue_series_display(
    double stored_information_mean_scaled,
    double stored_energy_mean_scaled) noexcept {
    // DrawNaoPiLaoDu formats the already-stored float fields with "%0.1f".
    // The default conversion mode rounds an exact halfway decimal to even.
    return {
        std::nearbyint(stored_information_mean_scaled * 10.0) / 10.0,
        std::nearbyint(stored_energy_mean_scaled * 10.0) / 10.0};
}

IEChangeComment ie_change_comment_values(double first_m,
                                         double second_m) noexcept {
    if (!std::isfinite(first_m) || !std::isfinite(second_m)) {
        return {std::numeric_limits<double>::quiet_NaN(),
                std::numeric_limits<double>::quiet_NaN()};
    }
    const float first = binary32(first_m);
    const float second = binary32(second_m);
    if (!std::isfinite(first) || !std::isfinite(second)) {
        return {std::numeric_limits<double>::quiet_NaN(),
                std::numeric_limits<double>::quiet_NaN()};
    }
    return {static_cast<double>(first), static_cast<double>(second)};
}

double ie_correlation_value(double i1, double e1) noexcept {
    // This is the expression in Add_FT_Data after the two M fields have been
    // loaded as float. The outer cast is the stored report-curve ordinate.
    const float numerator = binary32(i1);
    const float denominator = binary32(e1);
    return static_cast<double>(binary32(
        static_cast<double>(numerator) * 10.0 /
        static_cast<double>(denominator)));
}

IECorrelationCurvePoint ie_correlation_curve_point(
    double time_interval, double information_i1, double energy_e1) noexcept {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    if (!std::isfinite(time_interval) || !std::isfinite(information_i1) ||
        !std::isfinite(energy_e1)) {
        return {nan, nan};
    }
    const float time = binary32(time_interval);
    const float information = binary32(information_i1);
    const float energy = binary32(energy_e1);
    if (!std::isfinite(time) || !std::isfinite(information) ||
        !std::isfinite(energy)) {
        return {nan, nan};
    }
    // Add_FT_Data stores dt1 and the binary32 ratio in an _HPDF_Point.
    return {static_cast<double>(time),
            ie_correlation_value(static_cast<double>(information),
                                 static_cast<double>(energy))};
}

double mean_ie_correlation(const double* i1, const double* e1,
                           std::size_t count) noexcept {
    if (count == 0) return 0.0;
    float sum = binary32(ie_correlation_value(i1[0], e1[0]));
    for (std::size_t i = 1; i < count; ++i) {
        const float value = binary32(ie_correlation_value(i1[i], e1[i]));
        sum = add_binary32(sum, value);
    }
    return static_cast<double>(binary32(static_cast<double>(sum) /
                                       static_cast<double>(count)));
}

double ie_correlation_average_display(double stored_mean) noexcept {
    const float stored = binary32(stored_mean);
    if (!std::isfinite(stored)) return static_cast<double>(stored);
    return std::nearbyint(static_cast<double>(stored) * 100.0) / 100.0;
}

IEChangeCommentDisplay ie_change_comment_display(
    double stored_first, double stored_second) noexcept {
    // Each DrawQingXuBianHua formatted field is widened from its stored float.
    return {ie_correlation_average_display(stored_first),
            ie_correlation_average_display(stored_second)};
}

EnergyCurvePoint energy_curve_point(double information_i1,
                                    double energy_e1) noexcept {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    if (!std::isfinite(information_i1) || !std::isfinite(energy_e1)) {
        return {nan, nan};
    }
    const float information = binary32(information_i1);
    const float energy = binary32(energy_e1);
    if (!std::isfinite(information) || !std::isfinite(energy)) {
        return {nan, nan};
    }
    // DrawQingXuCurve reads each FT_DATA field as float and widens it to the
    // double used in the two products. Do not round the products to float.
    return {static_cast<double>(energy) * 10.0,
            static_cast<double>(information) * 100.0};
}

IEChangeCurvePoint ie_change_curve_point(double time_interval,
                                         double information_i1,
                                         double energy_e1) noexcept {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    if (!std::isfinite(time_interval) || !std::isfinite(information_i1) ||
        !std::isfinite(energy_e1)) {
        return {nan, nan, nan};
    }
    const float time = binary32(time_interval);
    const float information = binary32(information_i1);
    const float energy = binary32(energy_e1);
    if (!std::isfinite(time) || !std::isfinite(information) ||
        !std::isfinite(energy)) {
        return {nan, nan, nan};
    }
    // Draw_IE_Change reads the three stored floats, widens each to double,
    // then either emits it directly (time) or multiplies it for "%f". Keep
    // the products in double: rounding them to float would lose native digits.
    return {static_cast<double>(time),
            static_cast<double>(energy) * 10.0,
            static_cast<double>(information) * 100.0};
}

double normal_cdf_percent(double z) noexcept {
    if (std::isnan(z)) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    float input;
    const double maximum = static_cast<double>(std::numeric_limits<float>::max());
    if (z > maximum) {
        input = std::numeric_limits<float>::infinity();
    } else if (z < -maximum) {
        input = -std::numeric_limits<float>::infinity();
    } else {
        input = binary32(z);
    }
    // CPDFWriter.NORMSDIST consumes a float argument. Its erf argument,
    // signed addition and halving are binary64; the return expression is
    // converted to float, then the curve producer multiplies by 100f.
    const double sign = input < 0.0f ? -1.0 : 1.0;
    const double magnitude = static_cast<double>(std::abs(input));
    const double integral = std::erf(magnitude / std::sqrt(2.0));
    const float cdf = binary32((integral * sign + 1.0) * 0.5);
    return static_cast<double>(binary32(static_cast<double>(cdf) * 100.0f));
}

NormalCurvePoint brain_fatigue_reference_point(FatigueState state,
                                               std::size_t index) noexcept {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    float x = 0.0f;
    std::size_t count = 0;
    switch (state) {
    case FatigueState::Attention:
        x = -7.0f;
        count = 21;
        break;
    case FatigueState::Fatigue:
        x = -5.0f;
        count = 31;
        break;
    case FatigueState::Healthy:
        x = -2.0f;
        count = 21;
        break;
    case FatigueState::Excellent:
        x = 0.0f;
        count = 51;
        break;
    default:
        return {nan, nan};
    }
    if (index >= count) return {nan, nan};
    for (std::size_t i = 0; i < index; ++i) {
        // The legacy loop advances its float abscissa by the binary32 0.1f.
        x = add_binary32(x, 0.1f);
    }
    // DrawNaoPiLaoDuCurve: the two double constants are those emitted in
    // the local decompilation; their division is narrowed before NORMSDIST.
    const double normalized =
        (static_cast<double>(x) - (-0.578000009059906)) /
        1.9539999961853027;
    return {static_cast<double>(x), normal_cdf_percent(normalized)};
}

NormalCurvePoint vitality_reference_point(VitalityState state,
                                          std::size_t index) noexcept {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    float x = 0.0f;
    std::size_t count = 0;
    switch (state) {
    case VitalityState::Low:
        x = 0.0f;
        count = 21;
        break;
    case VitalityState::Normal:
        x = 1.0f;
        count = 21;
        break;
    case VitalityState::High:
        x = 2.0f;
        count = 21;
        break;
    default:
        return {nan, nan};
    }
    if (index >= count) return {nan, nan};
    for (std::size_t i = 0; i < index; ++i) {
        // DrawHuoLiDuCurve advances each state's float abscissa by 0.05f.
        x = add_binary32(x, 0.05f);
    }
    const double normalized =
        (static_cast<double>(x) - 1.4600000381469727) /
        0.36399999260902405;
    return {static_cast<double>(x), normal_cdf_percent(normalized)};
}

NormalCurvePoint concentration_reference_point(ConcentrationState state,
                                                std::size_t index) noexcept {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    float x = 0.0f;
    std::size_t count = 0;
    switch (state) {
    case ConcentrationState::Low:
        x = 0.0f;
        count = 36;
        break;
    case ConcentrationState::Normal:
        x = 35.0f;
        count = 36;
        break;
    case ConcentrationState::High:
        x = 70.0f;
        count = 31;
        break;
    default:
        return {nan, nan};
    }
    if (index >= count) return {nan, nan};
    for (std::size_t i = 0; i < index; ++i) {
        // DrawJiZhongDuCurve advances each state's float abscissa by 1.0f.
        x = add_binary32(x, 1.0f);
    }
    const double normalized =
        (static_cast<double>(x) - 50.0) /
        22.200000762939453;
    return {static_cast<double>(x), normal_cdf_percent(normalized)};
}

double brain_fatigue_level(const FatigueFactors& f) noexcept {
    // Coefficients restored from the vendor's report examples.  Depression
    // and happiness are approximately zero and are deliberately omitted.
    return -10.71672653
           - 0.00662734 * f.aggression_p7
           - 0.02222632 * f.stress_p6
           + 0.01967041 * f.tension_f5x
           - 0.00447605 * f.suspicious_p19
           + 0.07994228 * f.balance_p16
           + 0.02476272 * f.charm_p17
           + 0.03620473 * f.energy_p8
           + 0.07529462 * f.self_regulation_p18
           - 0.06156230 * f.depression_f6
           - 0.01179244 * f.neuroticism_f9;
}

double concentration_value(double fh_info_s) noexcept {
    if (!std::isfinite(fh_info_s)) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    // Result.xml Concentration: CPDFWriter+232.  The branch order and the
    // final binary32 store are those of the exported ViewResult routine.
    double mapped = 0.0;
    if (fh_info_s != 0.0) {
        const double raw = (1.0 - fh_info_s) * 100.0;
        if (raw >= 60.0) {
            mapped = (raw - 60.0) * 0.75 + 70.0;
        } else if (raw >= 35.0) {
            mapped = (raw - 35.0) * 1.4 + 35.0;
        } else if (raw < 0.0) {
            mapped = 0.0;
        } else {
            mapped = raw;
        }
    }
    return static_cast<double>(static_cast<float>(mapped));
}

double concentration_display(double stored_concentration) noexcept {
    const float stored = binary32(stored_concentration);
    if (!std::isfinite(stored)) return static_cast<double>(stored);
    return std::nearbyint(static_cast<double>(stored) * 100.0) / 100.0;
}

double brain_fatigue_level_view_result(
    const BrainFatigueViewResultInputs& inputs) noexcept {
    const FatigueFactors& f = inputs.factors;
    const double raw[10] = {
        f.aggression_p7, f.stress_p6, f.tension_f5x, f.suspicious_p19,
        f.balance_p16, f.charm_p17, f.energy_p8, f.self_regulation_p18,
        f.depression_f6, f.neuroticism_f9,
    };
    for (double value : raw) {
        if (!std::isfinite(value)) {
            return std::numeric_limits<double>::quiet_NaN();
        }
    }

    // Source literals are binary32 constants: the ten means precede the ten
    // deviations in the decompiled assignment block.
    constexpr float adult_mean[10] = {
        38.70063f, 30.6719379f, 27.3694458f, 32.177536f, 66.43478f,
        69.26095f, 20.5553131f, 67.61808f, 19.828186f, 32.2697639f,
    };
    constexpr float adult_deviation[10] = {
        7.3177104f, 6.531092f, 7.51859045f, 3.71574426f, 8.599049f,
        12.5412569f, 7.56512356f, 8.028731f, 3.819359f, 10.5067911f,
    };
    constexpr float teen_mean[10] = {
        44.41f, 29.79f, 24.14f, 32.79f, 72.05f,
        69.58f, 27.38f, 66.19f, 18.56f, 29.26f,
    };
    constexpr float teen_deviation[10] = {
        5.46f, 2.41f, 6.55f, 3.2f, 5.01f,
        6.32f, 3.75f, 4.34f, 2.93f, 4.02f,
    };
    constexpr float child_mean[10] = {
        39.81298f, 21.8506966f, 19.1332321f, 27.2575569f, 69.13147f,
        80.07361f, 29.96826f, 74.31639f, 21.8349686f, 37.5330544f,
    };
    constexpr float child_deviation[10] = {
        5.89358854f, 5.970405f, 9.149913f, 3.86652565f, 8.305112f,
        6.08070135f, 8.830614f, 6.1124053f, 3.20785475f, 10.6580954f,
    };

    const float* means = child_mean;
    const float* deviations = child_deviation;
    if (inputs.age_years >= 19) {
        means = adult_mean;
        deviations = adult_deviation;
    } else if (inputs.age_years >= 14) {
        means = teen_mean;
        deviations = teen_deviation;
    }

    float z[10];
    for (int i = 0; i < 10; ++i) {
        z[i] = static_cast<float>(
            (raw[i] - static_cast<double>(means[i])) /
            static_cast<double>(deviations[i]));
    }

    // Preserve the decompiled addition order.  In particular the second and
    // fourth nodes start with z[1] before z[0]; binary64 products/adds are
    // narrowed only at the assigned float node.
    const float node0 = static_cast<float>(
        static_cast<double>(z[0]) * 0.025024862959980965 -
        static_cast<double>(z[1]) * 0.37284171581268311 -
        static_cast<double>(z[2]) * 0.046594470739364624 -
        static_cast<double>(z[3]) * 0.22504459321498871 -
        static_cast<double>(z[4]) * 0.11945601552724838 +
        static_cast<double>(z[5]) * 0.31913435459136963 +
        static_cast<double>(z[6]) * 0.16093441843986511 +
        static_cast<double>(z[7]) * 0.17168010771274567 -
        static_cast<double>(z[8]) * 0.083250321447849274 -
        static_cast<double>(z[9]) * 0.058734085410833359);
    const float node1 = static_cast<float>(
        static_cast<double>(z[1]) * -0.039422865957021713 -
        static_cast<double>(z[0]) * 0.077313818037509918 +
        static_cast<double>(z[2]) * 0.33957749605178833 +
        static_cast<double>(z[3]) * 0.15996196866035461 -
        static_cast<double>(z[4]) * 0.00446113757789135 +
        static_cast<double>(z[5]) * 0.038587998598814011 -
        static_cast<double>(z[6]) * 0.010988594032824039 +
        static_cast<double>(z[7]) * 0.022553365677595139 -
        static_cast<double>(z[8]) * 0.44690513610839844 -
        static_cast<double>(z[9]) * 0.42054969072341919);
    const float node2 = static_cast<float>(
        static_cast<double>(z[0]) * 0.5001252293586731 +
        static_cast<double>(z[1]) * 0.012631642632186413 +
        static_cast<double>(z[2]) * 0.13212175667285919 +
        static_cast<double>(z[3]) * 0.4203772246837616 +
        static_cast<double>(z[4]) * 0.022559579461812973 +
        static_cast<double>(z[5]) * 0.01027232687920332 +
        static_cast<double>(z[6]) * 0.37151941657066345 +
        static_cast<double>(z[7]) * 0.029724230989813805 +
        static_cast<double>(z[8]) * 0.12052818387746811 -
        static_cast<double>(z[9]) * 0.0053564226254820824);
    const float node3 = static_cast<float>(
        static_cast<double>(z[1]) * 0.16619299352169037 -
        static_cast<double>(z[0]) * 0.08545985072851181 +
        static_cast<double>(z[2]) * 0.054307091981172562 +
        static_cast<double>(z[3]) * 0.070851594209671021 +
        static_cast<double>(z[4]) * 0.69925582408905029 +
        static_cast<double>(z[5]) * 0.019404033198952675 +
        static_cast<double>(z[6]) * 0.089062027633190155 +
        static_cast<double>(z[7]) * 0.3951212465763092 -
        static_cast<double>(z[8]) * 0.024174505844712257 +
        static_cast<double>(z[9]) * 0.0595753975212574);

    // The source guard starts with the second raw field (stress), then the
    // first, then the remaining eight.  It is not the sum of the z scores.
    const double sum = raw[1] + raw[0] + raw[2] + raw[3] + raw[4] +
                       raw[5] + raw[6] + raw[7] + raw[8] + raw[9];
    if (!(sum > 0.0)) return 0.0;
    return static_cast<double>(static_cast<float>(
        static_cast<double>(node0) * 0.8608 +
        static_cast<double>(node1) * 0.333 +
        static_cast<double>(node2) * 0.104 +
        static_cast<double>(node3) * 1.129));
}

double brain_fatigue_level_display(double unrounded_level) noexcept {
    const float stored = binary32(unrounded_level);
    if (!std::isfinite(stored)) return static_cast<double>(stored);
    return std::nearbyint(static_cast<double>(stored) * 100.0) / 100.0;
}

int examination_class_id_view_result(
    const ExaminationViewResultInputs& inputs) noexcept {
    const FatigueFactors& f = inputs.factors;
    const double raw[10] = {
        f.aggression_p7, f.stress_p6, f.tension_f5x, f.suspicious_p19,
        f.balance_p16, f.charm_p17, f.energy_p8, f.self_regulation_p18,
        f.depression_f6, f.neuroticism_f9,
    };
    for (double value : raw) {
        if (!std::isfinite(value)) return examination_class_id_invalid;
    }
    if (!std::isfinite(inputs.fh_info_s) ||
        !std::isfinite(inputs.information_minimum_scaled) ||
        !std::isfinite(inputs.information_mean_scaled)) {
        return examination_class_id_invalid;
    }

    // ViewResult lines 85517-85540: the attention mapping is kept in
    // binary64 for the classification logits.  The binary32 copy at +232 is
    // a different report field and must not be substituted here.
    double attention = 0.0;
    if (inputs.fh_info_s != 0.0) {
        const double raw_attention = (1.0 - inputs.fh_info_s) * 100.0;
        if (raw_attention >= 60.0) {
            attention = (raw_attention - 60.0) * 0.75 + 70.0;
        } else if (raw_attention >= 35.0) {
            attention = (raw_attention - 35.0) * 1.4 + 35.0;
        } else if (raw_attention < 0.0) {
            attention = 0.0;
        } else {
            attention = raw_attention;
        }
    }

    // ViewResult lines 85652-85661, in source order.  Products and additions
    // are binary64; only the weights named num2/num3/num4/num6/num7/num8 and
    // the mapped attention value num78 participate.
    double logit[10];
    logit[0] = f.stress_p6 * 3.46341 + f.aggression_p7 * 4.83583
             + f.tension_f5x * 1.28386 + f.balance_p16 * 1.56219
             + f.charm_p17 * 2.44942 - f.energy_p8 * 1.22029
             + attention * 0.75484 - 311.81368;
    logit[1] = f.aggression_p7 * 4.94541 + f.stress_p6 * 3.73655
             + f.tension_f5x * 1.37843 + f.balance_p16 * 1.59449
             + f.charm_p17 * 2.35183 - f.energy_p8 * 1.58434
             + attention * 0.72914 - 312.45296;
    logit[2] = f.stress_p6 * 3.74799 + f.aggression_p7 * 4.72049
             + f.tension_f5x * 1.48383 + f.balance_p16 * 1.59062
             + f.charm_p17 * 2.28071 - f.energy_p8 * 1.93519
             + attention * 0.80164 - 302.88388;
    logit[3] = f.aggression_p7 * 5.2428 + f.stress_p6 * 3.63359
             + f.tension_f5x * 1.30581 + f.balance_p16 * 1.48195
             + f.charm_p17 * 2.3795 - f.energy_p8 * 1.26316
             + attention * 0.70327 - 318.44382;
    logit[4] = f.aggression_p7 * 5.11197 + f.stress_p6 * 3.21305
             + f.tension_f5x * 1.08253 + f.balance_p16 * 1.37135
             + f.charm_p17 * 2.39345 - f.energy_p8 * 0.58568
             + attention * 0.71766 - 309.29522;
    logit[5] = f.aggression_p7 * 4.67601 + f.stress_p6 * 3.44886
             + f.tension_f5x * 2.37828 + f.balance_p16 * 1.15068
             + f.charm_p17 * 2.38876 - f.energy_p8 * 1.28082
             + attention * 0.7929 - 318.08924;
    logit[6] = f.aggression_p7 * 4.64819 + f.stress_p6 * 3.69949
             + f.tension_f5x * 1.40006 + f.balance_p16 * 1.28886
             + f.charm_p17 * 2.404 - f.energy_p8 * 1.8498
             + attention * 0.69657 - 280.3456;
    logit[7] = f.stress_p6 * 3.96145 + f.aggression_p7 * 5.05514
             + f.tension_f5x * 1.47811 + f.balance_p16 * 1.50612
             + f.charm_p17 * 2.15252 - f.energy_p8 * 1.78331
             + attention * 0.68639 - 304.49337;
    logit[8] = f.stress_p6 * 3.65757 + f.aggression_p7 * 5.90134
             + f.tension_f5x * 1.4652 + f.balance_p16 * 1.2965
             + f.charm_p17 * 2.25594 - f.energy_p8 * 1.73859
             + attention * 0.70676 - 324.97625;
    logit[9] = f.aggression_p7 * 4.33339 + f.stress_p6 * 3.97333
             + f.tension_f5x * 1.61499 + f.balance_p16 * 1.28067
             + f.charm_p17 * 1.90804 - f.energy_p8 * 1.83876
             + attention * 0.70978 - 260.65123;

    double exponential[10];
    for (int i = 0; i < 10; ++i) {
        exponential[i] = std::exp(logit[i]);
        if (!std::isfinite(exponential[i])) return examination_class_id_invalid;
    }
    // Source: num131 + num130 + num132 + ... + num139.  num131 is
    // exp(num119), num130 is exp(num120), and so on.  Reversing the
    // probability-array layout below must not reverse this accumulation.
    double total = exponential[0];
    for (int i = 1; i < 10; ++i) total += exponential[i];
    if (!std::isfinite(total) || !(total > 0.0)) {
        return examination_class_id_invalid;
    }

    // ViewResult lines 85919-85935 and the following scan store the
    // probabilities in reversed order relative to the logits, each as a
    // binary32 copy.  A strict comparison keeps the earlier array entry on a
    // tie.  Index 0 holds exp(logit[9])/total, so the original logit winner is
    // k = 9 - winning probability-array index.
    float probability[10];
    for (int i = 0; i < 10; ++i) {
        probability[i] = binary32(exponential[9 - i] / total);
        if (!std::isfinite(probability[i])) return examination_class_id_invalid;
    }
    int winning_index = 0;
    float largest = probability[0];
    for (int i = 1; i < 10; ++i) {
        if (probability[i] > largest) {
            largest = probability[i];
            winning_index = i;
        }
    }

    // CPDFWriter.AdjustResultValFirst, lines 84479-84517.  +340 and +352
    // are binary32 raw M copies of stress and balance.  +472 and +480 are
    // respectively the scaled minimum and mean of information maintained by
    // Add_FT_Data.  For index 4 the source's +388 test can never pass: +388
    // holds the binary32 reciprocal-distance ratio (in [0,1]), while the
    // condition requires it to exceed 50 and be below 60.  Both outcomes of
    // that dead conjunction therefore fall through to index 3.
    const float information_minimum =
        binary32(inputs.information_minimum_scaled);
    const float information_mean = binary32(inputs.information_mean_scaled);
    if (!std::isfinite(information_minimum) ||
        !std::isfinite(information_mean)) {
        return examination_class_id_invalid;
    }
    int adjusted = 9 - winning_index;
    if (adjusted == 4) {
        adjusted = 3;
    } else if (adjusted == 6 && binary32(f.balance_p16) > 51.0f) {
        adjusted = 2;
    } else if (adjusted == 7 && binary32(f.stress_p6) < 38.0f) {
        adjusted = 2;
    } else if (adjusted == 9 &&
               (information_mean < 30.0f || information_minimum <= 0.0f)) {
        adjusted = 10;
    }
    return 10 - adjusted;
}

double pleasure(const PleasureFactors& f) noexcept {
    // Legacy desktop ViewResult result.xml path (CPDFWriter+456 reconstructed
    // from the exported decompilation): binary32 copies of the first seven M
    // fields, binary32 P26*100, then eight two-centre squared distances.
    // Explicit casts preserve each decompiled rounding point and summation
    // order; the 1/d1 and 1/d2 inverses are evaluated in binary64.
    constexpr double mean[8] = {
        36.336112976074219, 32.175369262695313, 28.6108341217041,
        66.143241882324219, 66.212127685546875, 17.964906692504883,
        29.442037582397461, 55.671482086181641,
    };
    constexpr double sdev[8] = {
        6.8347158432006836, 7.3444147109985352, 7.4225831031799316,
        8.7076501846313477, 14.119479179382324, 6.385798454284668,
        11.712854385375977, 11.846807479858398,
    };
    constexpr float c1[8] = {
        1.14637375f, -1.48263955f, -1.21818554f, -0.257473677f,
        1.01042116f, 1.88779712f, 0.439834148f, -0.0696585551f,
    };
    constexpr float c2[8] = {
        2.03233314f, 0.271501184f, 0.158284649f, -1.56423271f,
        -0.376371562f, 0.341381043f, -0.3679192f, -2.139563f,
    };
    const float x[8] = {
        static_cast<float>(f.aggression_p7),
        static_cast<float>(f.stress_p6),
        static_cast<float>(f.tension_f5x),
        static_cast<float>(f.balance_p16),
        static_cast<float>(f.charm_p17),
        static_cast<float>(f.energy_p8),
        static_cast<float>(f.neuroticism_f9),
        static_cast<float>(f.extraversion_p26 * 100.0),
    };
    float a[8];
    float b[8];
    for (int i = 0; i < 8; ++i) {
        const float z = static_cast<float>(
            (static_cast<double>(x[i]) - mean[i]) / sdev[i]);
        const float p = z - c1[i];
        const float q = z - c2[i];
        a[i] = static_cast<float>(std::pow(static_cast<double>(p), 2.0));
        b[i] = static_cast<float>(std::pow(static_cast<double>(q), 2.0));
    }
    // Preserve the decompiled summation order (squared term 1, then 0, 2..7).
    const float d1 = static_cast<float>(
        static_cast<double>(a[1]) + static_cast<double>(a[0]) +
        static_cast<double>(a[2]) + static_cast<double>(a[3]) +
        static_cast<double>(a[4]) + static_cast<double>(a[5]) +
        static_cast<double>(a[6]) + static_cast<double>(a[7]));
    const float d2 = static_cast<float>(
        static_cast<double>(b[1]) + static_cast<double>(b[0]) +
        static_cast<double>(b[2]) + static_cast<double>(b[3]) +
        static_cast<double>(b[4]) + static_cast<double>(b[5]) +
        static_cast<double>(b[6]) + static_cast<double>(b[7]));
    const double inv_d1 = 1.0 / static_cast<double>(d1);
    const float stored_inv_d1 = static_cast<float>(inv_d1);
    const float stored_ratio = static_cast<float>(
        static_cast<double>(stored_inv_d1) /
        (1.0 / static_cast<double>(d2) + inv_d1));
    return static_cast<double>(stored_ratio * 100.0f);
}

double stability(double p27) noexcept {
    // P27 is stored as a 0..1 ratio in the native M block.
    return p27 * 100.0;
}

double stability_display(double p27) noexcept {
    if (!std::isfinite(p27)) return p27;
    return static_cast<double>(static_cast<float>(p27 * 100.0));
}

double mind_distribution_x_display(std::size_t index,
                                   double frames_per_second) noexcept {
    if (index >= 256 || !std::isfinite(frames_per_second) ||
        frames_per_second <= 0.0) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    // The desktop histogram retains a binary32 rate. Its displayed rate is
    // rounded to six significant decimal digits before generating x values.
    const double stored = static_cast<double>(static_cast<float>(frames_per_second));
    const int exponent = static_cast<int>(std::floor(std::log10(stored)));
    const double scale = std::pow(10.0, 5 - exponent);
    const double rounded_rate = std::round(stored * scale) / scale;
    const double x = (static_cast<double>(index) * rounded_rate) / 255.0;
    return static_cast<double>(static_cast<float>(x));
}

double mind_distribution_base_display(std::size_t index,
                                      double frames_per_second) noexcept {
    if (index >= 256 || !std::isfinite(frames_per_second) ||
        frames_per_second <= 0.0) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    const double stored = static_cast<double>(static_cast<float>(frames_per_second));
    const int exponent = static_cast<int>(std::floor(std::log10(stored)));
    const double scale = std::pow(10.0, 5 - exponent);
    const double rounded_rate = std::round(stored * scale) / scale;
    // Binary64 divide/multiply produces the stored binary32 abscissa. Keep the
    // squared difference in binary64, then narrow once at the expf argument.
    // Narrowing the difference before squaring changes the boundary text at
    // index 44 for fps 4.964148 from native 0.023702 to 0.023703.
    const float x = static_cast<float>((static_cast<double>(index) / 255.0) *
                                       rounded_rate);
    const float mean = 2.0f;
    const float sdev = 0.421f;
    const double difference = static_cast<double>(x) - static_cast<double>(mean);
    const double variance_denominator = static_cast<double>(sdev) * 2.0 *
                                        static_cast<double>(sdev);
    const float exponent_argument = static_cast<float>(
        -difference * difference / variance_denominator);
    const float gaussian = std::exp(exponent_argument);
    const double normalization = 1.0 /
        (static_cast<double>(std::sqrt(6.2831853071795862)) *
         static_cast<double>(sdev));
    return static_cast<double>(
        static_cast<float>(normalization * static_cast<double>(gaussian)));
}

double mind_distribution_y_display(std::size_t index, double raw_count,
                                   double anchor_count) noexcept {
    if (index >= 256 || !std::isfinite(raw_count) ||
        !std::isfinite(anchor_count) || raw_count < 0.0 || anchor_count <= 0.0) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    if (index < 6) return 0.0;
    if (raw_count > anchor_count) {
        const double micro = std::min(2.0, std::floor(raw_count / anchor_count));
        return micro * 1.0e-6;
    }
    const float raw32 = static_cast<float>(raw_count);
    const float anchor32 = static_cast<float>(anchor_count);
    if (!std::isfinite(raw32) || !std::isfinite(anchor32) || anchor32 <= 0.0f) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    return static_cast<double>(static_cast<float>(raw32 / anchor32));
}

std::size_t mind_distribution_anchor_index(const double* raw_counts,
                                            std::size_t count) noexcept {
    if (raw_counts == nullptr || count != 256) {
        return mind_distribution_invalid_anchor;
    }
    for (std::size_t i = 0; i < count; ++i) {
        if (!std::isfinite(raw_counts[i]) || raw_counts[i] < 0.0) {
            return mind_distribution_invalid_anchor;
        }
    }
    std::size_t best = mind_distribution_invalid_anchor;
    double best_raw = 0.0;
    for (std::size_t i = 6; i < count; ++i) {
        const double value = raw_counts[i];
        if (value > 0.0 && value <= 1'000'000.0 && value > best_raw) {
            best = i;
            best_raw = value;
        }
    }
    return best;
}

double mind_distribution_y_display_from_raw(const double* raw_counts,
                                             std::size_t count,
                                             std::size_t index) noexcept {
    const std::size_t anchor = mind_distribution_anchor_index(raw_counts, count);
    if (anchor == mind_distribution_invalid_anchor) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    // Validate the output index before evaluating raw_counts[index]. The
    // selector above has already proved count == 256 and raw_counts != null.
    if (index >= count) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    return mind_distribution_y_display(index, raw_counts[index], raw_counts[anchor]);
}

double mind_distribution_y_display_from_fh_ha(std::size_t index,
                                              const std::int32_t* parsed_ha,
                                              std::size_t count) noexcept {
    if (parsed_ha == nullptr || count != 256 || index >= count) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    float maximum = 0.0f;
    for (std::size_t i = 0; i < count; ++i) {
        if (parsed_ha[i] < 0) {
            return std::numeric_limits<double>::quiet_NaN();
        }
        const float candidate = static_cast<float>(parsed_ha[i]);
        if (candidate > maximum) maximum = candidate;
    }
    if (!(maximum > 0.0f) || !std::isfinite(maximum)) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    // ReadXML already parsed the integers; ViewResult casts each loaded value
    // to binary32, finds the maximum, divides in binary64, then stores float.
    const float numerator = static_cast<float>(parsed_ha[index]);
    const double ratio = static_cast<double>(numerator) /
                         static_cast<double>(maximum);
    return static_cast<double>(static_cast<float>(ratio));
}

double vitality_display(double fh_info_m) noexcept {
    if (!std::isfinite(fh_info_m)) return fh_info_m;
    return std::nearbyint(fh_info_m * 100.0) / 100.0;
}

VitalityState vitality_state(double fh_info_m) noexcept {
    if (!std::isfinite(fh_info_m)) return VitalityState::Unknown;
    // ViewResult stores a binary32 copy in CPDFWriter+228 before the PDF
    // writer classifies it. The comparisons are strict branches at 1f and 2f.
    const float stored_m = binary32(fh_info_m);
    if (stored_m < 1.0f) return VitalityState::Low;
    if (stored_m < 2.0f) return VitalityState::Normal;
    return VitalityState::High;
}

double emotional_variation_display(double p23_sum_vi) noexcept {
    const float stored = binary32(p23_sum_vi);
    if (!std::isfinite(stored)) return static_cast<double>(stored);
    return std::nearbyint(static_cast<double>(stored) * 10.0) / 10.0;
}

EmotionalVariationState emotional_variation_state(double p23_sum_vi) noexcept {
    const float stored = binary32(p23_sum_vi);
    if (!std::isfinite(stored)) return EmotionalVariationState::Unknown;
    if (stored < 6.0f) return EmotionalVariationState::VeryLow;
    if (stored < 10.0f) return EmotionalVariationState::VeryStable;
    if (stored < 20.0f) return EmotionalVariationState::Stable;
    if (stored < 30.0f) return EmotionalVariationState::Unstable;
    return EmotionalVariationState::VeryUnstable;
}

ConcentrationState concentration_state(double serialized_value) noexcept {
    if (!std::isfinite(serialized_value)) return ConcentrationState::Unknown;
    if (serialized_value < 30.0) return ConcentrationState::Low;
    if (serialized_value < 80.0) return ConcentrationState::Normal;
    return ConcentrationState::High;
}

ConcentrationState concentration_state_view_result(double fh_info_s) noexcept {
    // CPDFWriter+232 receives concentration_value(), already a widened
    // binary32. DrawJiZhongDu then uses strict branches at 30f and 80f.
    const double stored_value = concentration_value(fh_info_s);
    if (!std::isfinite(stored_value)) return ConcentrationState::Unknown;
    if (stored_value < 30.0) return ConcentrationState::Low;
    if (stored_value < 80.0) return ConcentrationState::Normal;
    return ConcentrationState::High;
}

PsychFactorState psych_factor_state(double serialized_average, double range_min,
                                    double range_max) noexcept {
    if (!std::isfinite(serialized_average) || !std::isfinite(range_min) ||
        !std::isfinite(range_max) || range_min > range_max) {
        return PsychFactorState::Unknown;
    }
    if (serialized_average < range_min) return PsychFactorState::Low;
    if (serialized_average > range_max) return PsychFactorState::High;
    return PsychFactorState::Normal;
}

const PsychFactorRangeEntry* psych_factor_range_entry(int factor_index) noexcept {
    if (factor_index < 0 ||
        static_cast<std::size_t>(factor_index) >= psych_factor_range_entry_count) {
        return nullptr;
    }
    return &psych_factor_ranges[factor_index];
}

FatigueState fatigue_state(double level) noexcept {
    if (level < -5.0) return FatigueState::Attention;
    if (level < -2.0) return FatigueState::Fatigue;
    if (level < 0.0) return FatigueState::Healthy;
    return FatigueState::Excellent;
}

FatigueState brain_fatigue_state_view_result(double unrounded_level) noexcept {
    if (!std::isfinite(unrounded_level)) return FatigueState::Unknown;
    if (unrounded_level < -5.0) return FatigueState::Attention;
    if (unrounded_level < -2.0) return FatigueState::Fatigue;
    if (unrounded_level < 0.0) return FatigueState::Healthy;
    return FatigueState::Excellent;
}

double round_to(double value, int places) noexcept {
    if (!std::isfinite(value)) return value;
    double scale = 1.0;
    for (int i = 0; i < places; ++i) scale *= 10.0;
    return std::round(value * scale) / scale;
}

}  // namespace vibra::portable::derived
