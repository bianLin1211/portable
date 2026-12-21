#pragma once

#include "vibra/derived.hpp"

#include <cstddef>
#include <string_view>

// Fixed Simplified-Chinese report text recovered from the legacy desktop
// ExaminationResult output. Strings are UTF-8 without a BOM or terminator in the view.
namespace vibra::portable::report {

inline constexpr std::size_t examination_catalog_entry_count = 11;

struct ExaminationCatalogEntry {
    int class_id;
    std::string_view name;
    std::string_view group;
    bool has_observed_text;
    std::string_view description;
    std::string_view suggestion;
};

// Return the entry for class_id in [0, 10], or nullptr outside that catalog.
// The returned pointer/views refer to static storage for the process lifetime.
// Text is populated only for classes observed in the retained native cohort.
const ExaminationCatalogEntry* examination_catalog_entry(int class_id) noexcept;

inline constexpr std::size_t emotional_variation_text_entry_count = 6;

struct EmotionalVariationTextEntry {
    derived::EmotionalVariationState state;
    bool has_observed_text;
    std::string_view decision;
    std::string_view text;
};

// Return the observed legacy-desktop Simplified-Chinese text for a recovered
// EmotionalVariationState, or nullptr for an invalid enumerator. The returned
// views use static storage. VeryLow has one historical observation; Unknown is
// a non-finite migration convention and deliberately has no invented text or
// decision. This table does not classify inputs, translate other versions, or
// substitute displayed decimals for the raw state classifier in derived.hpp.
const EmotionalVariationTextEntry* emotional_variation_text_entry(
    derived::EmotionalVariationState state) noexcept;

inline constexpr std::size_t psych_factor_title_entry_count = 12;

struct PsychFactorTitleEntry {
    int factor_index;
    std::string_view title;
};

// Return the fixed legacy Psycho-physiologicalState factor title at index
// [0, 11], or nullptr outside that range. The 12 titles were the same and in
// this order in all 1,896 reports; titles are static UTF-8 views.
const PsychFactorTitleEntry* psych_factor_title_entry(int factor_index) noexcept;

inline constexpr std::size_t psych_factor_judge_text_entry_count = 4;

struct PsychFactorJudgeTextEntry {
    derived::PsychFactorState state;
    bool has_observed_text;
    std::string_view text;
};

// Return fixed desktop judge text recovered from the native cohort. Low,
// Normal and High are observed; Unknown is a portable migration convention and
// deliberately has no invented text. This table neither classifies a value
// nor formats it; use psych_factor_state() for decision recovery.
const PsychFactorJudgeTextEntry* psych_factor_judge_text_entry(
    derived::PsychFactorState state) noexcept;

inline constexpr std::size_t brain_fatigue_state_text_entry_count = 5;

struct BrainFatigueStateTextEntry {
    derived::FatigueState state;
    bool has_observed_text;
    std::string_view text;
};

// Return the observed BrainFatigue/State text content. All four classified
// states occur in the retained cohort. Unknown is an unobserved portable
// state and deliberately has no invented text; invalid enumerators return null.
// This is a serialized-label lookup, not a classifier or severity ranking.
const BrainFatigueStateTextEntry* brain_fatigue_state_text_entry(
    derived::FatigueState state) noexcept;

inline constexpr std::size_t vitality_state_text_entry_count = 4;

struct VitalityStateTextEntry {
    derived::VitalityState state;
    bool has_observed_text;
    std::string_view text;
};

// Return the observed Vitality @decision text for Low, Normal and High.
// Unknown is an unobserved portable state with no invented text; invalid
// enumerators return null. Classification and numeric display are separate.
const VitalityStateTextEntry* vitality_state_text_entry(
    derived::VitalityState state) noexcept;

inline constexpr std::size_t concentration_state_text_entry_count = 4;

struct ConcentrationStateTextEntry {
    derived::ConcentrationState state;
    bool has_observed_text;
    std::string_view text;
};

// Return the observed Concentration @decision text for Low, Normal and High.
// Unknown is an unobserved portable state with no invented text; invalid
// enumerators return null. Classification and numeric display are separate.
const ConcentrationStateTextEntry* concentration_state_text_entry(
    derived::ConcentrationState state) noexcept;

enum class StateOfMindPleasureAxis {
    Pleasure = 0,
    Stability = 1,
};

inline constexpr std::size_t state_of_mind_pleasure_metadata_entry_count = 2;

struct StateOfMindPleasureMetadataEntry {
    StateOfMindPleasureAxis axis;
    std::string_view title;
    int minimum;
    int maximum;
    int balance_maximum;
};

// Return the fixed legacy StateOfMind/Pleasure axis metadata, or nullptr for
// an invalid enumerator. The titles are static UTF-8 views; the three integers
// are the serialized axis descriptors (not a classifier or a validated scale).
// In every retained report the order was Pleasure, Stability. The six-decimal
// balance values are separate derived quantities and are not stored here.
const StateOfMindPleasureMetadataEntry* state_of_mind_pleasure_metadata_entry(
    StateOfMindPleasureAxis axis) noexcept;

inline constexpr std::size_t mind_distribution_explanation_entry_count = 1;

struct MindDistributionExplanationEntry {
    std::string_view title;
    std::string_view text;
};

// Return the index-th fixed legacy MindDistribution/Explanation resource, or
// nullptr outside [0, 0]. The title and body are static UTF-8 views recovered
// verbatim from the desktop XML writer. This is explanatory report copy, not
// a computed diagnosis or a portable medical claim.
const MindDistributionExplanationEntry* mind_distribution_explanation_entry(
    std::size_t index) noexcept;

enum class BrainFatigueCurveAnnotationKind {
    DefBrainCurve = 0,
    DefEnergyCurve = 1,
};

inline constexpr std::size_t brain_fatigue_curve_annotation_entry_count = 2;

struct BrainFatigueCurveAnnotationEntry {
    BrainFatigueCurveAnnotationKind kind;
    std::string_view element;
    std::string_view x_title;
    std::string_view y_title;
};

// Return the fixed legacy BrainFatigue reference-curve annotations, or nullptr
// for an invalid enumerator. element is the serialized child tag; x_title and
// y_title are the exact UTF-8 values of the XML x/y attributes (not evaluated
// coordinates, axis scales, or a model of the 21/31/21/51 brain-fatigue points
// or the 21 energy points). The four DefBrainCurve category labels remain in
// brain_fatigue_state_text_entry(); no second copy or classification is added.
const BrainFatigueCurveAnnotationEntry* brain_fatigue_curve_annotation_entry(
    BrainFatigueCurveAnnotationKind kind) noexcept;

enum class IEChangeCurveAnnotationKind {
    ECurve = 0,
    ICurve = 1,
};

inline constexpr std::size_t ie_change_curve_annotation_entry_count = 2;

struct IEChangeCurveAnnotationEntry {
    IEChangeCurveAnnotationKind kind;
    std::string_view element;
    std::string_view title;
    std::string_view x_title;
    std::string_view y_title;
};

// Return the fixed legacy IE_Change E_Curve/I_Curve annotations, or nullptr
// for an invalid enumerator. element is the serialized child tag; title,
// x_title and y_title are the exact UTF-8 attribute values in that order
// (title, x, y). This table neither interprets the numeric min/average/max
// attributes nor evaluates or rescales the time-series coordinates. The
// serialized labels are static report text, not a unit conversion or a display
// formatter; invalid enumerators never select a fallback entry.
const IEChangeCurveAnnotationEntry* ie_change_curve_annotation_entry(
    IEChangeCurveAnnotationKind kind) noexcept;

inline constexpr std::size_t ie_correlation_annotation_entry_count = 1;

struct IECorrelationAnnotationEntry {
    std::string_view section_title;
    std::string_view average_element;
    std::string_view average_title;
    std::string_view curve_element;
    std::string_view curve_x_title;
};

// Return the fixed legacy IE_Correlation XML annotations, or nullptr outside
// [0, 0]. section_title is the serialized IE_Correlation title; the average
// child carries the fixed title view stored in this table; the Curve child has
// only an x title ("t(s)"), with no serialized y attribute. These are static
// UTF-8 report labels, not the
// numeric average, evaluated coordinates, inferred units, or a replacement for
// either curve display API. The count is one entry, not a number of reports.
const IECorrelationAnnotationEntry* ie_correlation_annotation_entry(
    std::size_t index) noexcept;

enum class DefCurveAnnotationKind {
    Vitality = 0,
    Concentration = 1,
};

inline constexpr std::size_t def_curve_annotation_entry_count = 2;

struct DefCurveAnnotationEntry {
    DefCurveAnnotationKind kind;
    std::string_view section_element;
    std::string_view curve_element;
    std::string_view x_title;
    std::string_view y_title;
};

// Return the fixed legacy Vitality/DefCurve or Concentration/DefCurve
// annotations, or nullptr for an invalid enumerator. section_element names
// the serialized parent, curve_element is its DefCurve child, and x_title and
// y_title are the exact UTF-8 XML attribute values. These are static report
// labels, not evaluated points, an axis scale, a classifier, or a unit
// conversion. The Low/Normal/High state labels remain owned by the existing
// vitality_state_text_entry() and concentration_state_text_entry() tables;
// no second state-title table or numeric curve calculation is added here.
const DefCurveAnnotationEntry* def_curve_annotation_entry(
    DefCurveAnnotationKind kind) noexcept;

enum class BrainFatigueFieldAnnotationKind {
    State = 0,
    Level = 1,
    Information = 2,
    Energy = 3,
};

inline constexpr std::size_t brain_fatigue_field_annotation_entry_count = 4;

struct BrainFatigueFieldAnnotationEntry {
    BrainFatigueFieldAnnotationKind kind;
    std::string_view element;
    std::string_view title;
};

// Return the fixed title attributes of the four leading BrainFatigue report
// fields, or nullptr for an invalid enumerator. element is the serialized child
// tag and title is the exact UTF-8 title attribute value. These are static
// report labels only: the dynamic leaf values, their formatting, classification
// and the two reference curves are not represented here. The duplicate State
// title in DefBrainCurve remains curve evidence, and displayed state text is
// still owned by brain_fatigue_state_text_entry().
const BrainFatigueFieldAnnotationEntry* brain_fatigue_field_annotation_entry(
    BrainFatigueFieldAnnotationKind kind) noexcept;

enum class MindDistributionHeadingAnnotationKind {
    Section = 0,
    DistributionCurve = 1,
    BaseCurve = 2,
};

inline constexpr std::size_t mind_distribution_heading_annotation_entry_count = 3;

struct MindDistributionHeadingAnnotationEntry {
    MindDistributionHeadingAnnotationKind kind;
    std::string_view element;
    std::string_view title;
};

// Return the fixed title attributes of the MindDistribution section and its
// two curve containers, or nullptr for an invalid enumerator. element is the
// serialized tag and title is the exact UTF-8 title attribute value. These are
// static report headings only. Explanation's title and long body remain owned
// by mind_distribution_explanation_entry(); curve coordinates, counts, anchor
// selection and normalization are not interpreted or calculated here.
const MindDistributionHeadingAnnotationEntry* mind_distribution_heading_annotation_entry(
    MindDistributionHeadingAnnotationKind kind) noexcept;

inline constexpr std::size_t state_of_mind_heading_annotation_entry_count = 1;

struct StateOfMindHeadingAnnotationEntry {
    std::string_view element;
    std::string_view title;
};

// Return the fixed StateOfMind section heading annotation at index zero, or
// nullptr otherwise. element is the serialized section tag and title is the
// exact UTF-8 title attribute value. This is a static report heading only.
// The serialized Pleasure children, their axis titles and metadata remain
// owned by state_of_mind_pleasure_metadata_entry(); the child texts and any
// axis values, classification, balance or rendering are not interpreted here.
const StateOfMindHeadingAnnotationEntry* state_of_mind_heading_annotation_entry(
    std::size_t index) noexcept;

enum class VitalityConcentrationHeadingAnnotationKind {
    Vitality = 0,
    Concentration = 1,
};

inline constexpr std::size_t vitality_concentration_heading_annotation_entry_count = 2;

struct VitalityConcentrationHeadingAnnotationEntry {
    VitalityConcentrationHeadingAnnotationKind kind;
    std::string_view element;
    std::string_view title;
};

// Return the fixed root title attributes of the serialized Vitality and
// Concentration sections, or nullptr for an invalid enumerator. element is
// the section tag and title is the exact UTF-8 title attribute value. These
// are static report headings only. The separate DefCurve x labels, state
// text, formatted value and decision attributes are not interpreted here.
const VitalityConcentrationHeadingAnnotationEntry*
vitality_concentration_heading_annotation_entry(
    VitalityConcentrationHeadingAnnotationKind kind) noexcept;

inline constexpr std::size_t ie_change_comment_annotation_entry_count = 1;

struct IEChangeCommentAnnotationEntry {
    std::string_view element;
    std::string_view title;
};

// Return the fixed IE_Change/Comment title annotation at index zero, or nullptr
// otherwise. element is the serialized child tag and title is its exact UTF-8
// title attribute value. This is a static report annotation only. The child's
// dynamic numeric text is not parsed, rounded, formatted or rendered here; its
// existing owners remain the IE change comment value and display APIs. The two
// curve annotations and the rest of IE_Change are unchanged.
const IEChangeCommentAnnotationEntry* ie_change_comment_annotation_entry(
    std::size_t index) noexcept;

}  // namespace vibra::portable::report
