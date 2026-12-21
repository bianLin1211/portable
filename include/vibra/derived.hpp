#pragma once

#include <cstddef>
#include <cstdint>

// Pure, scalar implementations of derived values that have been checked against
// reports produced by the native vendor runtime.  These are the report/derived
// layer, not the native vibration-imaging front end.
namespace vibra::portable::derived {

// Inputs are the values in the native M.xml <M> block.
struct PleasureFactors {
    double aggression_p7;
    double stress_p6;
    double tension_f5x;
    double balance_p16;
    double charm_p17;
    double energy_p8;
    double neuroticism_f9;
    double extraversion_p26;  // Raw M value, around 1. The function scales it by 100.
};

struct FatigueFactors {
    double aggression_p7;
    double stress_p6;
    double tension_f5x;
    double suspicious_p19;
    double balance_p16;
    double charm_p17;
    double energy_p8;
    double self_regulation_p18;
    double depression_f6;
    double neuroticism_f9;
};

struct InformationEnergy {
    double information;  // Source binary32 frame sum / count, then * 100f.
    double energy;       // Source binary32 frame sum / count, then * 10f.
};

struct ScaledSummary {
    double minimum;  // Source per-frame binary32 minimum, then scaled in binary32.
    double mean;     // Source binary32 frame sum / count, then scaled in binary32.
    double maximum;
};

struct EnergyCurvePoint {
    double energy_x;       // Widened frame E1 times the binary64 constant 10.0.
    double information_y;  // Widened frame I1 times the binary64 constant 100.0.
};

struct IEChangeCurvePoint {
    double time_x;         // Widened frame dt1 used as the common E/I curve abscissa.
    double energy_y;       // Widened frame E1 times the binary64 constant 10.0.
    double information_y;  // Widened frame I1 times the binary64 constant 100.0.
};

struct IECorrelationCurvePoint {
    double time_x;         // Widened binary32 FT dt1 stored as the point abscissa.
    double correlation_y;  // Widened binary32 correlation ordinate from Add_FT_Data.
};

struct NormalCurvePoint {
    double x;  // binary32 point abscissa widened to double.
    double y;  // binary32 normal-CDF percentage widened to double.
};

struct IEChangeSummary {
    ScaledSummary information;  // I1 * 100.
    ScaledSummary energy;       // E1 * 10.
};

struct IEChangeComment {
    double first;   // Widened binary32 stored value for raw M item index 13.
    double second;  // Widened binary32 stored value for raw M item index 14.
};

// Final two-decimal display values for IE_Change/Comment, one per field.
struct IEChangeCommentDisplay {
    double first;
    double second;
};

// The two one-decimal series fields written under BrainFatigue by
// CPDFWriter.DrawNaoPiLaoDu. Each value is the stored binary32 mean widened
// back to binary64 and rounded to one decimal using the default
// nearest, ties-to-even printf mode.
struct BrainFatigueSeriesDisplay {
    double information;  // BrainFatigue/Information, from CPDFWriter+480.
    double energy;       // BrainFatigue/Energy, from CPDFWriter+492.
};

// The three one-decimal attributes of one IE_Change curve, as numeric display
// values (not localized text). The source widens its stored binary32 summary
// fields to double and formats them with "%0.1f": E_Curve reads +484/+492/+488
// for min/average/max and I_Curve reads +472/+480/+476.
struct IEChangeCurveDisplay {
    double minimum;  // min
    double mean;     // average
    double maximum;  // max
};

struct IEChangeSummaryDisplay {
    IEChangeCurveDisplay information;  // I_Curve
    IEChangeCurveDisplay energy;       // E_Curve
};

// CPDFWriter.Add_FT_Data: left-to-right binary32 accumulation, count division
// in binary64 followed by binary32 rounding, and binary32 report scaling.
// Empty input returns zero. Inputs are narrowed to binary32 as native fields;
// non-finite or zero-denominator inputs are outside the observed domain and
// are not clamped or repaired here.
double mean_information(const double* i1, std::size_t count) noexcept;
double mean_energy(const double* e1, std::size_t count) noexcept;
InformationEnergy information_energy(const double* i1, const double* e1,
                                     std::size_t count) noexcept;

// Binary32-widened range and mean of IE_Change, recovered from Add_FT_Data.
// The minima/maxima are selected before the final binary32 scaling. Inputs are
// the per-frame FT I1/E1 pairs; empty input returns all zeroes.
IEChangeSummary ie_change_summary(const double* i1, const double* e1,
                                  std::size_t count) noexcept;

// Recovered final display of the six IE_Change min/average/max attributes
// from CPDFWriter.Draw_IE_Change (:19611-19616, :20170-20205). Add_FT_Data
// stores the scaled binary32 summaries exposed by ie_change_summary above.
// The writer widens each stored float back to double and emits "%0.1f", with
// E_Curve using energy and I_Curve using information. Consume the already
// stored scaled values in stored_summary, not raw frame means. This helper
// performs only the final nearest, ties-to-even one-decimal rounding and
// returns numeric values; the caller applies display formatting. Negative
// zero is preserved. Non-finite stored values follow nearbyint's usual
// infinities/NaN propagation and are outside the observed report domain.
IEChangeSummaryDisplay ie_change_summary_display(
    const IEChangeSummary& stored_summary) noexcept;

// Recovered formatting for BrainFatigue/Information and BrainFatigue/Energy
// from CPDFWriter.DrawNaoPiLaoDu (:18121-18330). Add_FT_Data stores the
// scaled binary32 means at CPDFWriter+480 and +492; DrawNaoPiLaoDu widens each
// stored float back to double and emits it with "%0.1f". The inputs here are
// those already-stored scaled means, for example ie_change_summary(...).
// information.mean and energy.mean. This helper performs only the final
// nearest, ties-to-even one-decimal rounding; it does not accumulate frames.
// It returns numeric values, not localized text. Negative zero is preserved;
// non-finite stored values are returned unchanged and are outside the
// observed native report domain.
BrainFatigueSeriesDisplay brain_fatigue_series_display(
    double stored_information_mean_scaled,
    double stored_energy_mean_scaled) noexcept;

// Recovered from the legacy desktop ViewResult and DrawQingXuBianHua XML
// branch. ViewResult narrows raw M item indices 13 and 14 through binary32 into
// CPDFWriter+536/+540. The writer widens those stored floats back to double and
// formats them as "(%0.2f,%0.2f)" in IE_Change/Comment. Return the two widened
// stored values; ie_change_comment_display performs the final two-decimal
// rounding before serialization. Non-finite input, or finite input whose
// binary32 narrowing overflows, returns both fields as quiet NaNs outside the
// observed domain.
IEChangeComment ie_change_comment_values(double first_m,
                                         double second_m) noexcept;

// One IE_Correlation/Curve/@y value from the CPDFWriter routine: operand and
// quotient binary32 rounding, formula (double)I1 * 10.0 / (double)E1. The
// binary32 result is widened to double; the caller still applies serialization.
double ie_correlation_value(double i1, double e1) noexcept;

// One serialized coordinate of IE_Correlation/Curve, recovered from
// CPDFWriter.Add_FT_Data (:84217-84476) and Draw_IE_Correlation's XML branch
// (:20600-20630). Add_FT_Data copies FT_DATA+8 (dt1) into the x slot and writes
// its binary32 (I1 * 10 / E1) result into the point's y slot. The writer later
// widens both stored floats to double and formats them with "%f". The caller
// supplies frame order and serializes the two returned numbers to six decimals.
// Non-finite input, or finite input whose binary32 narrowing overflows, returns
// both fields as quiet NaNs. For finite narrowed inputs a zero E1 follows the
// existing IEEE-754 division contract of ie_correlation_value; it is not
// clamped or repaired. No interpolation or frame selection is performed here.
IECorrelationCurvePoint ie_correlation_curve_point(double time_interval,
                                                  double information_i1,
                                                  double energy_e1) noexcept;

// CPDFWriter.Add_FT_Data: binary32 sum of the per-frame correlation values,
// binary64 division by count, then binary32 rounding. Empty input returns zero.
// Inputs with a zero or non-finite E1 are outside the observed report domain
// and are neither clamped nor replaced. The caller applies report formatting.
double mean_ie_correlation(const double* i1, const double* e1,
                           std::size_t count) noexcept;

// Final legacy-desktop display stage for IE_Correlation/@average. The input is
// the stored binary32 mean widened to double, for example the return value of
// mean_ie_correlation. CPDFWriter.Draw_IE_Correlation (:20586-20630) reads that
// stored float, widens it, and emits it with "%0.2f". Narrow to binary32 again
// (idempotent for a stored mean), then round to hundredths using the current
// floating-point rounding environment (default: nearest, ties to even).
// Return the numeric result, not a string; preserve signed zero. Non-finite
// input or narrowing overflow returns the widened binary32 image. This helper
// neither accumulates frames nor changes the upstream mean, coordinates,
// classification, or formatting locale.
double ie_correlation_average_display(double stored_mean) noexcept;

// Final legacy-desktop display stage for both fields of IE_Change/Comment.
// Each input is a stored binary32 value widened to double, such as one field
// returned by ie_change_comment_values. DrawQingXuBianHua (:20210) widens the
// two stored floats and emits "(%0.2f,%0.2f)". Narrow each input independently
// to binary32 (idempotent for stored values), then round to hundredths under
// the current floating-point rounding environment (default: nearest, ties to
// even). Return numeric values, not text. Preserve signed zero. A non-finite
// input or narrowing overflow returns its widened binary32 image without
// affecting the other field. This does not alter upstream values, coordinates,
// classifications, serialization, or locale.
IEChangeCommentDisplay ie_change_comment_display(double stored_first,
                                                double stored_second) noexcept;

// One recovered coordinate pair in BrainFatigue/DefEnergyCurve, from the
// serialization branch of the legacy desktop CPDFWriter.DrawQingXuCurve.
// Unlike ie_change_summary's binary32 report scaling, each frame's FT input is
// first narrowed to binary32, widened to binary64, then multiplied by the
// binary64 constant 10.0 (x, E1) or 100.0 (y, I1). The caller supplies frame
// order and still applies six-decimal serialization. Non-finite inputs, or
// finite inputs whose binary32 narrowing overflows, return NaNs outside the
// observed finite-frame domain. This helper does not select the 21 frames.
EnergyCurvePoint energy_curve_point(double information_i1,
                                    double energy_e1) noexcept;

// One frame of both legacy IE_Change curves from Draw_IE_Change's XML branch
// (:20170-20309). The stored E1, I1 and dt1 fields are float (input elements
// E1, I1 and dt1 of FT/bt in the retained files). The source widens each field
// to double, formats time as "%f", and multiplies the widened E1/I1 by the
// binary64 constants 10.0/100.0 before "%f" serialization. E_Curve and I_Curve
// share the same time_x; the caller formats all three values to six decimals.
// Non-finite input, or finite input whose binary32 narrowing overflows, returns
// all fields as quiet NaNs. No clamping, interpolation or array selection is
// performed here.
IEChangeCurvePoint ie_change_curve_point(double time_interval,
                                         double information_i1,
                                         double energy_e1) noexcept;

// Recovered legacy CPDFWriter.NORMSDIST: the input is narrowed to binary32,
// |z| / sqrt(2.0) and erf use binary64, the signed half-sum is narrowed to
// binary32, then multiplied by 100.0f and stored as binary32 before widening.
// This is the ordinate construction used by the legacy reference curves, not
// an approximation fitted to the report text. Non-finite input returns NaN;
// finite magnitude beyond binary32 returns the corresponding 0/100 endpoint.
// The caller can format the widened result; for the brain curves that is six
// decimal places. This function does not sample the CDF.
double normal_cdf_percent(double z) noexcept;

double brain_fatigue_level(const FatigueFactors& factors) noexcept;

// Inputs captured by the legacy desktop ViewResult routine for its second
// brain-fatigue report value (CPDFWriter+236).  factors are the raw binary64
// <M> values at M-section item indices 3..12, not standardized values.
struct BrainFatigueViewResultInputs {
    FatigueFactors factors;
    int age_years;
};

// Recovered from the local decompilation of the desktop ViewResult routine:
// three age bands select ten binary32 means/deviations; ten standardized
// scores are binary32, combined in four binary32 weighted nodes, then blended
// to binary32.  The sum guard and weighted-summation orders follow the
// decompiled routine.  A non-positive or non-finite sum of the ten raw M
// fields produces zero.  Non-finite factors return quiet NaN; extreme finite
// inputs that overflow an intermediate binary32 are outside the tested domain.
// The historical result.xml <BrainFatigue><Level> is this value formatted to
// two decimals.  This is distinct from the older empirical
// brain_fatigue_level(FatigueFactors) above.
double brain_fatigue_level_view_result(
    const BrainFatigueViewResultInputs& inputs) noexcept;

// Native desktop BrainFatigue/Level display. DrawNaoPiLaoDu reads the stored
// binary32 CPDFWriter+236 value, widens it to double and formats "%0.2f".
// This helper narrows the supplied computed Level to binary32 (idempotent for
// a value already returned by brain_fatigue_level_view_result), then rounds
// to hundredths using nearest with exact ties to even. It returns that numeric
// value; the caller formats two decimals. Non-finite inputs and finite values
// overflowing binary32 return their binary32 image widened (including signed
// zero and infinities). This display rounding is distinct from the unrounded
// value consumed by brain_fatigue_state_view_result.
double brain_fatigue_level_display(double unrounded_level) noexcept;

// Inputs consumed while the legacy desktop ViewResult routine selects the
// report's ExaminationResult/@class_id.  factors are the same ten raw binary64
// M values used above.  fh_info_s is raw <FH_info><item><S>.  The last two
// fields are the binary32-widened CPDFWriter+472/+480 values: minimum and mean
// of the per-frame information series, scaled by 100 (the information member
// of ie_change_summary(i1, e1, count) supplies both).
struct ExaminationViewResultInputs {
    FatigueFactors factors;
    double fh_info_s;
    double information_minimum_scaled;
    double information_mean_scaled;
};

// No native class id uses this sentinel.  It marks non-finite inputs or a
// non-finite/zero softmax normalizer outside the source's observed domain.
inline constexpr int examination_class_id_invalid = -1;

// Recovered from the legacy desktop ViewResult and AdjustResultValFirst paths:
// ten binary64 logits feed exp and a binary64 softmax; ten binary32
// probabilities are argmax-scanned, then four result adjustments are applied
// before class_id = 10 - adjusted_index is stored.  The tested cohort covers
// every transition, including the split outputs, and all 1,896 class ids match.
// The stress/balance comparisons use binary32 raw M fields; the information
// cutoffs use the stored +472/+480 fields above.  The source's +388 pleasure
// conjunction in the index-4 branch is unreachable (that field holds a
// binary32 reciprocal-distance ratio in [0,1], never >50); index 4 therefore
// always becomes index 3.  Class 6 is consequently not produced.  The source
// has no arithmetic-domain guards: this migration entry point returns
// examination_class_id_invalid instead of a guessed class on those inputs.
int examination_class_id_view_result(
    const ExaminationViewResultInputs& inputs) noexcept;

// Recovered from the same desktop ViewResult routine (CPDFWriter+232, drawn
// as concentration): consume raw <FH_info><item><S> and map
// r = (1-S)*100 through two slope changes, clamp negative r to zero, then
// store binary32.  S == 0 produces zero.  The returned value is the stored
// binary32 widened to double; the caller formats the native two decimals.
// Non-finite S returns quiet NaN.  This computes the old report's hidden
// numeric concentration, not a decision label or a new-SDK certification.
double concentration_value(double fh_info_s) noexcept;

// Native desktop Concentration/@value display. DrawJiZhongDu reads the stored
// binary32 CPDFWriter+232 value, widens it to double and formats "%0.2f".
// This helper narrows the supplied value to binary32 (idempotent for the
// widened value returned by concentration_value), then rounds to hundredths
// using nearest with exact ties to even. It returns that numeric value; the
// caller formats two decimals. Non-finite inputs and finite values overflowing
// binary32 return their binary32 image widened, including signed zero and
// infinities. This final display step does not alter concentration_value or
// the unrounded stored score consumed by concentration_state_view_result.
double concentration_display(double stored_concentration) noexcept;

// Legacy desktop ViewResult result.xml path (the second reconstructed blend,
// CPDFWriter+456): binary32 fields, standardized scores, two-centre squared
// distances and reciprocal blend, with the documented intermediate casts.
// All 1,896 legacy result.xml Pleasure values match in binary32 (bitwise) and
// as six-decimal text; the stored float widened to double is returned. This
// supersedes the Round162 binary64-distance path (+388) and the Round151 fit.
double pleasure(const PleasureFactors& factors) noexcept;
double stability(double p27) noexcept;

// Native desktop result.xml StateOfMind/Pleasure(title=稳定性)/@value:
// serialize the finite P27 ratio multiplied by 100, rounded to binary32,
// then shown with six decimal places. Returns that binary32 value widened
// to double; the caller's report formatter supplies the six digits.
// Non-finite input is returned unchanged and is not a native report value.
double stability_display(double p27) noexcept;

// Native desktop result.xml MindDistribution/DistributionCurve/@x for the
// 256-point legacy histogram. The observed renderer first rounds the stored
// binary32 frame rate to six significant decimal digits, evaluates
// index * rounded_rate / 255 in binary64, then stores/outputs binary32.
// This reproduces all 485,376 native x texts in the 1,896-pair cohort at six
// decimals. It is an axis-coordinate helper only: no histogram count or y
// normalization is implied. Returns NaN outside index < 256, finite fps > 0.
double mind_distribution_x_display(std::size_t index,
                                   double frames_per_second) noexcept;

// MindDistribution/BaseCurve y helper for the legacy 256-point Gaussian.
// CPDFWriter.DrawXinTaiFenBu consumes NormalDistribution<float>(x, 2.0f,
// 0.421f). The rate is the six-significant-digit binary32-derived value used
// by mind_distribution_x_display; x is binary32. The squared difference and
// division by sdev*2*sdev use binary64, with one narrowing at the expf
// argument. The expf result, normalization product and stored ordinate are
// binary32, then widened here for the caller's six-decimal formatter.
// This corrected candidate reproduces all 485,376 observed y texts, including
// the nine 4.964148/index 44 points at 0.023702. The earlier extra narrowing
// of the difference produced 0.023703 at those points and is superseded.
// Text agreement does not claim access to the legacy runtime's private bits.
// Returns NaN outside index < 256 or finite fps > 0. It does not emit
// DistributionCurve, choose an anchor, or write a report.
double mind_distribution_base_display(std::size_t index,
                                      double frames_per_second) noexcept;

// CONDITIONAL empirical helper for legacy MindDistribution y texts. This was
// recovered before the FH source path below was identified and is retained for
// compatibility with the frozen observations; prefer
// mind_distribution_y_display_from_fh_ha for new report code. The caller
// must already know the native unique 1.000000 anchor count. It does NOT select
// that anchor from raw counts. Bins 0..5 reproduce the observed zero mask;
// bins 6..255 at or below the anchor normalize binary32(raw)/binary32(anchor);
// above the anchor they use min(2, floor(raw/anchor)) in millionths. The latter
// bounded bucket rule fits all 55 observed excess points, but only one has a
// quotient above 3, so the cap and vendor internal arithmetic are not proven.
// Returns a numeric y value; the report formatter supplies six decimals.
// Non-finite counts, raw < 0, anchor <= 0, or index >= 256 return NaN.
double mind_distribution_y_display(std::size_t index, double raw_count,
                                   double anchor_count) noexcept;

// Sentinel returned when no positive raw count at bins 6..255 is at or below
// the fixed historical anchor cutoff.
inline constexpr std::size_t mind_distribution_invalid_anchor = 256;

// Empirical anchor selection for a complete aligned h=0 count array. Retained
// for the old empirical from_raw helper, not used by the recovered FH path. All 1,896
// legacy curves are consistent with selecting the largest positive raw count
// in bins 6..255 that is <= 1,000,000. The observations identify a cutoff range
// [996,723, 1,002,299), not the vendor's exact constant. Returns the lowest
// index on a tie (ties were not observed), or invalid_anchor when count != 256,
// input is null, any count is negative/non-finite, or no positive candidate
// exists. This selects a display anchor; it does not produce histogram counts.
std::size_t mind_distribution_anchor_index(const double* raw_counts,
                                           std::size_t count) noexcept;

// Historical unconditional empirical y display model for aligned h=0 counts:
// select the capped anchor above, then apply mind_distribution_y_display to
// the requested index. Fits all 485,376 native six-decimal y texts in the
// historical cohort (with the documented excess bucket caveat), but is not a
// stable ABI, a proof of the vendor's internal cutoff/arithmetic, or an SDK
// report producer. Invalid array/index returns NaN; caller formats six digits.
double mind_distribution_y_display_from_raw(const double* raw_counts,
                                            std::size_t count,
                                            std::size_t index) noexcept;

// Recovered legacy MindDistribution/DistributionCurve y path. ReadXML loads
// each M.xml FH/item/ha through the desktop pugixml child_value_int binding
// into an int32 FH_DATA field. ViewResult finds the largest binary32 cast of
// those already-parsed integers, then stores
// binary32(binary32(float(ha[index])) / max_float). It does not consume the
// aligned histH raw counts directly. This distinction matters because 55
// large FH counts are serialized in scientific notation in the historical
// cohort and the legacy reader keeps only the leading integer digits (1 or 2).
// Passing the fully expanded scientific value here will not reproduce that
// report. The caller must supply the integer values actually loaded by that
// reader. No bins 0..5 mask is applied here: observed zeros come from input.
// Formatting to six decimals is the caller's responsibility. Returns the
// binary32 result widened to double; invalid index/count/negative entries,
// zero maximum, null or non-256 arrays return NaN. Exact on all 485,376
// observed y texts in the legacy 1,896-pair cohort; not a new-SDK guarantee.
double mind_distribution_y_display_from_fh_ha(std::size_t index,
                                              const std::int32_t* parsed_ha,
                                              std::size_t count) noexcept;

// Native desktop result.xml Vitality/@value: FH_info/item/M shown at two
// decimal places (scaled binary64 rounding to nearest, exact ties to even).
// This differs from the general round_to() ties-away-from-zero contract.
// Input is already in report units; no scaling or clamping is applied.
double vitality_display(double fh_info_m) noexcept;

enum class VitalityState {
    Unknown,  // Non-finite input; not observed in native reports.
    Low,      // binary32(raw FH_info/item/M) < 1
    Normal,   // 1 <= binary32(raw FH_info/item/M) < 2
    High,     // binary32(raw FH_info/item/M) >= 2
};

// Recovered native desktop Vitality/@decision. ViewResult stores
// binary32(FH_info/item/M) in CPDFWriter+228; DrawHuoLiDu then tests < 1.0f,
// else < 2.0f, else high. Thus the input is narrowed before classification,
// and raw 2.0 is High. This supersedes the earlier inclusive-2.0 candidate.
// Do not classify from vitality_display(): displayed 1.00 and 2.00 occur in
// two adjacent native states. The recovered branch rules are exact; ordinary
// values in all 1,896 historical reports match, but no historical raw value
// is exactly on a cut or rounds across one. Non-finite input returns Unknown.
VitalityState vitality_state(double fh_info_m) noexcept;

// Native desktop result.xml EmotionalVariation/@value. ViewResult narrows the
// M/P23 ΣVi double into binary32 at CPDFWriter+416; DrawXinLiZhuangTaiBiao
// then prints the widened stored float with "%0.1f". This helper performs that
// binary32 narrowing before decimal rounding (nearest, ties to even). It does
// not compute ΣVi upstream. Input is in report units; no clamping is applied.
// A non-finite stored float is returned unchanged as double.
double emotional_variation_display(double p23_sum_vi) noexcept;

enum class EmotionalVariationState {
    Unknown,       // Non-finite binary32 image (migration convention).
    VeryLow,       // stored float < 6.0f
    VeryStable,    // 6.0f <= stored float < 10.0f
    Stable,        // 10.0f <= stored float < 20.0f
    Unstable,      // 20.0f <= stored float < 30.0f
    VeryUnstable,  // stored float >= 30.0f
};

// Recovered native result.xml EmotionalVariation/@decision. ViewResult stores
// (float)M/P23 ΣVi at CPDFWriter+416; DrawXinLiZhuangTaiBiao tests that float
// against 6f, 10f, 20f and 30f with strict less-than branches, otherwise
// VeryUnstable. Consume the raw M double, not either displayed decimal text.
// The binary32 image is classified, so input values between cuts that round to
// a cut take the upper branch. Non-finite images return Unknown only as a
// migration convention; the native historical cohort contains none.
EmotionalVariationState emotional_variation_state(double p23_sum_vi) noexcept;

enum class ConcentrationState {
    Unknown,  // Non-finite input; no numeric attention value is computed here.
    Low,      // serialized value < 30
    Normal,   // 30 <= serialized value < 80
    High,     // serialized value >= 80
};

// Candidate classifier for the native result.xml Concentration/@value already
// serialized with two decimal places. It matches all 1,896 observed native
// decisions, but does not compute the hidden attention score. No sample had
// serialized value exactly 30.00 or 80.00; equality assignments are conventions
// from the documented cut points, not independently observed boundary probes.
// Retained for compatibility with the historical serialized-value analysis;
// prefer concentration_state_view_result() when the FH_info S input is known.
ConcentrationState concentration_state(double serialized_value) noexcept;

// Recovered native desktop Concentration/@decision. ViewResult computes
// binary32(concentration_value(fh_info_s)) into CPDFWriter+232, and
// DrawJiZhongDu tests < 30.0f, else < 80.0f, else high. In particular this
// consumes the hidden unrounded score, not the displayed two-decimal value:
// e.g. a hidden 29.999998 shows 30.00 but remains Low, and 79.999992 shows
// 80.00 but remains Normal. Non-finite S or non-finite derived score returns
// Unknown. No XML parsing or display formatting is performed here.
ConcentrationState concentration_state_view_result(double fh_info_s) noexcept;

enum class PsychFactorState {
    Unknown,  // Non-finite input or inverted bounds: portable migration convention.
    Low,      // serialized M average < range_min
    Normal,   // range_min <= serialized M average <= range_max
    High,     // serialized M average > range_max
};

// Recovered from CPDFWriter.DrawXinLiZhuangTaiBiao: the legacy desktop source
// compares the serialized M average with this factor's static range_min and
// range_max. Strict < lower is Low; strict > upper is High; all other finite
// ordered pairs, including equality at either bound, are Normal. Non-finite
// input or inverted bounds map to Unknown as a portable migration convention,
// not as a legacy claim. This consumes already-derived values and does not
// compute M factors, the min/max series, or six-decimal display formatting.
PsychFactorState psych_factor_state(double serialized_average, double range_min,
                                    double range_max) noexcept;

// Static per-factor integer bounds serialized as range_min/range_max by
// CPDFWriter.DrawXinLiZhuangTaiBiao for the legacy desktop result.xml.  The
// order is the native twelve-item Factor order (the title order is exposed by
// report_text::psych_factor_title_entry).  DrawXinLiZhuangTaiBiao formats two
// module integer arrays with "%d"; these entries are metadata only.  Feed
// their bounds to psych_factor_state(), or recalculate the serialized M
// average separately for the observed lower/upper comparisons.
struct PsychFactorRangeEntry {
    int factor_index;  // zero-based native Factor/item position
    int range_min;     // inclusive lower bound for the Normal state
    int range_max;     // inclusive upper bound for the Normal state
};

inline constexpr std::size_t psych_factor_range_entry_count = 12;

// Return the static entry for a valid factor index, otherwise nullptr.
const PsychFactorRangeEntry* psych_factor_range_entry(int factor_index) noexcept;

enum class FatigueState {
    Attention,   // level < -5
    Fatigue,     // -5 <= level < -2
    Healthy,     // -2 <= level < 0
    Excellent,   // level >= 0
    Unknown,     // Non-finite input to brain_fatigue_state_view_result.
};

// Classify the unrounded binary32-widened Level produced by
// brain_fatigue_level_view_result(). DrawNaoPiLaoDu loads CPDFWriter+236 and
// tests the float against -5f, -2f and 0f with strict less-than branches;
// otherwise it is Excellent. This source rule agrees with the native
// BrainFatigue/State label for all 1,896 legacy reports. Observed raw values
// lie in four disjoint ranges; no historical value is exactly on a cut.
// Classification MUST use the unrounded numeric Level, not its two-decimal
// text: three native reports display -0.00 or -5.00 but retain the raw sign.
// Non-finite input returns Unknown. This does not parse XML or format text.
FatigueState brain_fatigue_state_view_result(double unrounded_level) noexcept;

// Recovered legacy DrawNaoPiLaoDuCurve reference plots, independent of the
// report's measured brain-fatigue level. Four FatigueState values select the
// source's binary32 x-lattice and point counts: Attention (-7.0, step 0.1f,
// 21 points), Fatigue (-5.0, 31), Healthy (-2.0, 21), Excellent (0.0, 51).
// Each x is accumulated with binary32 step addition; z=((double)x + 0.578...)
// / 1.954 is narrowed to binary32 for normal_cdf_percent. Returns widened
// binary32 x and y, ready for one-decimal x and six-decimal y serialization.
// Unknown or an out-of-range index returns NaNs. This does not classify the
// measured level or generate the measured-level cutoff on the plot.
NormalCurvePoint brain_fatigue_reference_point(FatigueState state,
                                               std::size_t index) noexcept;

// Recovered legacy DrawHuoLiDuCurve and DrawJiZhongDuCurve fixed reference
// plots. Vitality: Low starts at 0.0, Normal at 1.0 and High at 2.0; each
// has 21 points and advances by binary32 0.05f. Concentration: Low starts
// at 0, Normal at 35 and High at 70; counts are 36, 36 and 31, advancing
// by binary32 1.0f. Both standardize the accumulated binary32 x with the
// recovered legacy constants, narrow the ratio to binary32, and pass it to
// normal_cdf_percent. Returned x/y are widened binary32. The state selects
// a fixed curve; it does not classify the measured report value. Unknown,
// other invalid enum values, or an out-of-range index return NaNs.
NormalCurvePoint vitality_reference_point(VitalityState state,
                                          std::size_t index) noexcept;
NormalCurvePoint concentration_reference_point(ConcentrationState state,
                                                std::size_t index) noexcept;

FatigueState fatigue_state(double level) noexcept;

// Decimal report rounding, with ties rounded away from zero.
// Supported range: 0 <= places <= 9. Non-finite inputs are returned unchanged.
double round_to(double value, int places) noexcept;

}  // namespace vibra::portable::derived
