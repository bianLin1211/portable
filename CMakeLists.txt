cmake_minimum_required(VERSION 3.16)
project(vibra_portable VERSION 0.1.0 LANGUAGES CXX)

option(BUILD_SHARED_LIBS "Build vibra_portable as a shared library instead of a static archive" OFF)
option(VIBRA_REPRODUCIBLE_BUILD "Request deterministic MSVC library objects and images" ON)
include(GNUInstallDirs)
find_package(Threads REQUIRED)

add_library(vibra_portable src/histogram.cpp src/derived.cpp src/report_text.cpp src/aura.cpp
                                   src/aura_front.cpp src/frame.cpp src/spectrum.cpp
                                 src/frame_spectrum.cpp src/period_stats.cpp src/f1x.cpp src/procdt_histogram.cpp
                                 src/native_report_histogram.cpp
                                 src/native_report_row_bounds.cpp
                                 src/native_report_row_histograms.cpp
                                 src/native_contour_bounds.cpp
                                 src/histh_statistics.cpp
                                   src/histh_xml.cpp
                                    src/histh_measurement.cpp
                                    src/recovered_report_histh_measurement.cpp
                                    src/histh_pipeline.cpp
                                   src/measurement_xml.cpp
                                   src/f6_report_factor_accumulator.cpp
                                   src/f6f9_report_groups_candidate.cpp
                                   src/f6f9_aggregation.cpp
                                  src/f6f9_timed_statistics.cpp
                                   src/f1x_ring.cpp src/default_stream.cpp
                                   src/aura_record.cpp src/engine_clock.cpp
                                    src/timed_default_stream.cpp src/platform_clock.cpp
                                    src/shape_response.cpp src/gaussian_kernel.cpp
                                    src/gaussian_sample.cpp
                                    src/profile_summary.cpp
                                    src/threshold_matrix.cpp
                                    src/grid_average.cpp
                                    src/aura_interior_centroid.cpp
                                    src/signed_spread.cpp src/threshold_mask.cpp
                                    src/nonzero_columns.cpp src/nonzero_rows.cpp
                                    src/interior_gap.cpp src/pair_ramp.cpp
                                     src/sliding_mean.cpp src/weighted_center.cpp
                                     src/nonzero_erosion.cpp
                                     src/zero_neighbor_mark.cpp
                                     src/neighbor_pruning.cpp
                                     src/index_state.cpp
                                     src/c_api.cpp)
target_include_directories(vibra_portable PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
target_compile_features(vibra_portable PUBLIC cxx_std_17)
if(VIBRA_REPRODUCIBLE_BUILD AND MSVC AND MSVC_VERSION GREATER_EQUAL 1944)
    # Scope: the installed library only, not generated PDBs, logs, or the
    # MSBuild bookkeeping in the build tree.  Normalize paths that MSVC embeds
    # in object debug metadata, then rebuild a static archive from relative
    # member names because lib.exe also records the spelling of input paths.
    # Deterministic archive normalization applies only to the installed static library.
    file(TO_NATIVE_PATH "${CMAKE_CURRENT_BINARY_DIR}" _vibra_repro_build_dir)
    target_compile_options(vibra_portable PRIVATE
        /Brepro /experimental:deterministic /Z7
        "/pathmap:${_vibra_repro_build_dir}=C:\\__vibra_repro__")
    target_link_options(vibra_portable PRIVATE /Brepro)
    if(NOT BUILD_SHARED_LIBS)
        add_custom_command(TARGET vibra_portable POST_BUILD
            COMMAND "${CMAKE_COMMAND}"
                "-DVIBRA_LIB_EXE=${CMAKE_AR}"
                "-DVIBRA_ARCHIVE=$<TARGET_FILE:vibra_portable>"
                "-DVIBRA_OBJECT_DIR=${CMAKE_CURRENT_BINARY_DIR}/vibra_portable.dir/$<CONFIG>"
                "-DVIBRA_CMAKE=${CMAKE_COMMAND}"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/normalize_msvc_archive.cmake"
            VERBATIM)
    endif()
elseif(VIBRA_REPRODUCIBLE_BUILD AND MSVC)
    message(WARNING "VIBRA_REPRODUCIBLE_BUILD requires MSVC 19.44 or newer for the verified deterministic profile")
endif()
set_target_properties(vibra_portable PROPERTIES
    VERSION ${PROJECT_VERSION}
    SOVERSION ${PROJECT_VERSION_MAJOR}
    EXPORT_NAME portable)
if(WIN32 AND BUILD_SHARED_LIBS)
    # Export the explicit retained C++ allowlist plus the five cross-namespace helpers
    # consumed by the existing shared-library validators.  Automatic PE
    # exports would also expose C-wrapper-only special members and would fail
    # the strict R08.6 export check.  The versioned C API uses
    # VIBRA_C_BUILD_DLL and is exported independently by the linker.
    target_compile_definitions(vibra_portable PRIVATE VIBRA_C_BUILD_DLL)
    set_target_properties(vibra_portable PROPERTIES WINDOWS_EXPORT_ALL_SYMBOLS OFF)
    target_sources(vibra_portable PRIVATE abi/vibra_portable_v0_1.def)
endif()

add_executable(validate_native tests/validate_native.cpp)
target_link_libraries(validate_native PRIVATE vibra_portable)
enable_testing()
add_test(NAME native_histogram_vectors
         COMMAND validate_native ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_hist_vectors.tsv)

add_executable(validate_derived tests/validate_derived.cpp)
target_link_libraries(validate_derived PRIVATE vibra_portable)
add_test(NAME native_derived_vectors
         COMMAND validate_derived ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_derived_vectors.tsv)

add_executable(validate_report_text tests/validate_report_text.cpp)
target_link_libraries(validate_report_text PRIVATE vibra_portable)
add_test(NAME native_examination_report_text
         COMMAND validate_report_text ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_examination_report_text.tsv)
add_test(NAME native_emotional_variation_report_text
         COMMAND validate_report_text ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_examination_report_text.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_emotional_variation_text.tsv)
add_test(NAME native_psych_factor_report_text
         COMMAND validate_report_text ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_examination_report_text.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_emotional_variation_text.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_psych_factor_titles.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_psych_factor_judges.tsv)
add_test(NAME native_status_label_report_text
         COMMAND validate_report_text ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_examination_report_text.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_emotional_variation_text.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_psych_factor_titles.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_psych_factor_judges.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_brain_fatigue_state_text.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_vitality_state_text.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_concentration_state_text.tsv)

add_test(NAME native_static_annotation_report_text
         COMMAND validate_report_text ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_examination_report_text.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_emotional_variation_text.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_psych_factor_titles.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_psych_factor_judges.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_brain_fatigue_state_text.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_vitality_state_text.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_concentration_state_text.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_state_of_mind_metadata.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_mind_distribution_explanation.tsv)

add_test(NAME native_fatigue_curve_annotation_report_text
         COMMAND validate_report_text ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_examination_report_text.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_emotional_variation_text.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_psych_factor_titles.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_psych_factor_judges.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_brain_fatigue_state_text.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_vitality_state_text.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_concentration_state_text.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_state_of_mind_metadata.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_mind_distribution_explanation.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_brain_fatigue_curve_annotations.tsv)

add_test(NAME native_ie_change_curve_annotation_report_text
         COMMAND validate_report_text ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_examination_report_text.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_emotional_variation_text.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_psych_factor_titles.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_psych_factor_judges.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_brain_fatigue_state_text.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_vitality_state_text.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_concentration_state_text.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_state_of_mind_metadata.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_mind_distribution_explanation.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_brain_fatigue_curve_annotations.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_ie_change_curve_annotations.tsv)

add_test(NAME native_ie_correlation_annotation_report_text
         COMMAND validate_report_text ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_examination_report_text.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_emotional_variation_text.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_psych_factor_titles.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_psych_factor_judges.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_brain_fatigue_state_text.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_vitality_state_text.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_concentration_state_text.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_state_of_mind_metadata.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_mind_distribution_explanation.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_brain_fatigue_curve_annotations.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_ie_change_curve_annotations.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_ie_correlation_annotations.tsv)

add_test(NAME native_def_curve_annotation_report_text
         COMMAND validate_report_text ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_examination_report_text.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_emotional_variation_text.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_psych_factor_titles.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_psych_factor_judges.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_brain_fatigue_state_text.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_vitality_state_text.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_concentration_state_text.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_state_of_mind_metadata.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_mind_distribution_explanation.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_brain_fatigue_curve_annotations.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_ie_change_curve_annotations.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_ie_correlation_annotations.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_def_curve_annotations.tsv)

add_test(NAME native_brain_fatigue_field_annotation_report_text
         COMMAND validate_report_text ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_examination_report_text.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_emotional_variation_text.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_psych_factor_titles.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_psych_factor_judges.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_brain_fatigue_state_text.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_vitality_state_text.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_concentration_state_text.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_state_of_mind_metadata.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_mind_distribution_explanation.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_brain_fatigue_curve_annotations.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_ie_change_curve_annotations.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_ie_correlation_annotations.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_def_curve_annotations.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_brain_fatigue_field_annotations.tsv)

add_test(NAME native_state_of_mind_heading_report_text
         COMMAND validate_report_text ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_examination_report_text.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_emotional_variation_text.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_psych_factor_titles.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_psych_factor_judges.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_brain_fatigue_state_text.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_vitality_state_text.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_concentration_state_text.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_state_of_mind_metadata.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_mind_distribution_explanation.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_brain_fatigue_curve_annotations.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_ie_change_curve_annotations.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_ie_correlation_annotations.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_def_curve_annotations.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_brain_fatigue_field_annotations.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_mind_distribution_heading_annotations.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_state_of_mind_heading_annotations.tsv)

add_test(NAME native_vitality_concentration_heading_report_text
         COMMAND validate_report_text ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_examination_report_text.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_emotional_variation_text.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_psych_factor_titles.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_psych_factor_judges.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_brain_fatigue_state_text.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_vitality_state_text.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_concentration_state_text.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_state_of_mind_metadata.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_mind_distribution_explanation.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_brain_fatigue_curve_annotations.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_ie_change_curve_annotations.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_ie_correlation_annotations.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_def_curve_annotations.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_brain_fatigue_field_annotations.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_mind_distribution_heading_annotations.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_state_of_mind_heading_annotations.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_vitality_concentration_heading_annotations.tsv)

add_test(NAME native_ie_change_comment_annotation_report_text
         COMMAND validate_report_text ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_examination_report_text.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_emotional_variation_text.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_psych_factor_titles.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_psych_factor_judges.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_brain_fatigue_state_text.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_vitality_state_text.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_concentration_state_text.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_state_of_mind_metadata.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_mind_distribution_explanation.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_brain_fatigue_curve_annotations.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_ie_change_curve_annotations.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_ie_correlation_annotations.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_def_curve_annotations.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_brain_fatigue_field_annotations.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_mind_distribution_heading_annotations.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_state_of_mind_heading_annotations.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_vitality_concentration_heading_annotations.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_ie_change_comment_annotations.tsv)

add_executable(validate_psych_factor_thresholds tests/validate_psych_factor_thresholds.cpp)
target_link_libraries(validate_psych_factor_thresholds PRIVATE vibra_portable)
add_test(NAME native_psych_factor_range_metadata
         COMMAND validate_psych_factor_thresholds ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_psych_factor_thresholds.tsv)

add_executable(validate_aura tests/validate_aura.cpp)
target_link_libraries(validate_aura PRIVATE vibra_portable)
add_test(NAME native_aura_vectors
         COMMAND validate_aura ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_aura_vectors.tsv)

add_executable(validate_comfort tests/validate_comfort.cpp)
target_link_libraries(validate_comfort PRIVATE vibra_portable)
add_test(NAME native_comfort_vectors
         COMMAND validate_comfort ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_comfort_vectors.tsv)

add_executable(validate_anger tests/validate_anger.cpp)
target_link_libraries(validate_anger PRIVATE vibra_portable)
add_test(NAME native_anger_vectors
         COMMAND validate_anger ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_anger_vectors.tsv)

add_executable(validate_width_histogram tests/validate_width_histogram.cpp)
target_link_libraries(validate_width_histogram PRIVATE vibra_portable)
add_test(NAME native_width_histogram_vectors
         COMMAND validate_width_histogram ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_aura_hist_vectors.tsv)

add_executable(validate_frame tests/validate_frame.cpp)
target_link_libraries(validate_frame PRIVATE vibra_portable)
add_test(NAME native_source_frame_bytes
         COMMAND validate_frame ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_source_snapshot.bgr
                                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/input_f2_900.bgr
                                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/input_f2_900.bgr
                                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_mono8_gray.bgr
                                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/input_color_f1.bgr
                                 ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_mono8_color.bgr)

add_executable(validate_luminance tests/validate_luminance.cpp)
target_link_libraries(validate_luminance PRIVATE vibra_portable)
add_test(NAME native_luminance_f32_vectors
         COMMAND validate_luminance ${CMAKE_CURRENT_SOURCE_DIR}/testdata/input_gray_f0.bgr
                                    ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_luminance_gray_f0.f32
                                    ${CMAKE_CURRENT_SOURCE_DIR}/testdata/input_color_f1.bgr
                                    ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_luminance_color_f1.f32)

add_executable(validate_aura_front tests/validate_aura_front.cpp)
target_link_libraries(validate_aura_front PRIVATE vibra_portable)
add_test(NAME native_aura_default_front
         COMMAND validate_aura_front ${CMAKE_CURRENT_SOURCE_DIR}/testdata)

add_executable(validate_spectrum tests/validate_spectrum.cpp)
target_link_libraries(validate_spectrum PRIVATE vibra_portable)
add_test(NAME native_fft_ratio_vectors
         COMMAND validate_spectrum ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_fft_ratio_vectors.tsv)

add_executable(validate_frame_spectrum tests/validate_frame_spectrum.cpp)
target_link_libraries(validate_frame_spectrum PRIVATE vibra_portable)
add_test(NAME native_frame_spectrum_vectors
         COMMAND validate_frame_spectrum ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_frame_spectrum_vectors.tsv)

add_executable(validate_fft_twiddles tests/validate_fft_twiddles.cpp)
target_link_libraries(validate_fft_twiddles PRIVATE vibra_portable)
add_test(NAME native_fft_binary64_twiddles
         COMMAND validate_fft_twiddles ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_fft_twiddles.tsv)

add_executable(validate_frequency_histogram tests/validate_frequency_histogram.cpp)
target_link_libraries(validate_frequency_histogram PRIVATE vibra_portable)
add_test(NAME native_frequency_histogram_vectors
         COMMAND validate_frequency_histogram ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_frequency_histogram_vectors.tsv)

add_executable(validate_period_stats tests/validate_period_stats.cpp)
target_link_libraries(validate_period_stats PRIVATE vibra_portable)
add_test(NAME native_period_stats_vectors
         COMMAND validate_period_stats ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_period_vectors.tsv)

# Native AVX dual-ring replay.  The validator consumes the frozen raw getter
# trace and scalar observations; it has no vendor-DLL or Windows dependency.
add_executable(validate_native_avx_ring100 tests/validate_native_avx_ring100.cpp)
target_link_libraries(validate_native_avx_ring100 PRIVATE vibra_portable)
add_test(NAME native_avx_ring100_vectors
         COMMAND validate_native_avx_ring100
                 ${CMAKE_CURRENT_SOURCE_DIR}/../analysis/native_avx_callers_r68/avx_return_trace.tsv
                 ${CMAKE_CURRENT_SOURCE_DIR}/../analysis/native_avx_callers_r68/live.tsv)

# ProcDT statistics leaf. The native comparison tool is Windows-only and
# optional; this portable validator has no vendor-DLL dependency.
add_executable(validate_procdt_histogram tests/validate_procdt_histogram.cpp)
target_link_libraries(validate_procdt_histogram PRIVATE vibra_portable)
add_test(NAME portable_procdt_histogram_vectors
         COMMAND validate_procdt_histogram)

add_executable(validate_f6_report_candidate tests/validate_f6_report_candidate.cpp)
target_link_libraries(validate_f6_report_candidate PRIVATE vibra_portable)
add_test(NAME portable_f6_report_candidate_vectors
         COMMAND validate_f6_report_candidate)

add_executable(validate_report_groups_candidate tests/validate_report_groups_candidate.cpp)
target_link_libraries(validate_report_groups_candidate PRIVATE vibra_portable)
add_test(NAME portable_report_groups_candidate_vectors
         COMMAND validate_report_groups_candidate)

add_executable(validate_native_report_histogram tests/validate_native_report_histogram.cpp)
target_link_libraries(validate_native_report_histogram PRIVATE vibra_portable)
add_test(NAME portable_native_report_histogram_vectors
         COMMAND validate_native_report_histogram)

add_executable(validate_native_report_row_bounds tests/validate_native_report_row_bounds.cpp)
target_link_libraries(validate_native_report_row_bounds PRIVATE vibra_portable)
add_test(NAME portable_native_report_row_bounds_vectors
         COMMAND validate_native_report_row_bounds)

add_executable(validate_native_report_row_histograms tests/validate_native_report_row_histograms.cpp)
target_link_libraries(validate_native_report_row_histograms PRIVATE vibra_portable)
add_test(NAME portable_native_report_row_histograms_vectors
         COMMAND validate_native_report_row_histograms)

add_executable(validate_native_contour_bounds tests/validate_native_contour_bounds.cpp)
target_link_libraries(validate_native_contour_bounds PRIVATE vibra_portable)
add_test(NAME portable_native_contour_bounds_vectors
         COMMAND validate_native_contour_bounds)

add_executable(validate_histh_statistics tests/validate_histh_statistics.cpp)
target_link_libraries(validate_histh_statistics PRIVATE vibra_portable)
add_test(NAME portable_histh_statistics_vectors
         COMMAND validate_histh_statistics)

add_executable(validate_histh_xml_export tests/validate_histh_xml_export.cpp)
target_link_libraries(validate_histh_xml_export PRIVATE vibra_portable)
add_test(NAME portable_histh_xml_export_vectors
         COMMAND validate_histh_xml_export)

add_executable(validate_histh_measurement tests/validate_histh_measurement.cpp)
target_link_libraries(validate_histh_measurement PRIVATE vibra_portable)
add_test(NAME portable_histh_measurement_vectors
         COMMAND validate_histh_measurement)

add_executable(validate_recovered_report_histh_measurement
               tests/validate_recovered_report_histh_measurement.cpp)
target_link_libraries(validate_recovered_report_histh_measurement PRIVATE vibra_portable)
add_test(NAME portable_recovered_report_histh_measurement_vectors
         COMMAND validate_recovered_report_histh_measurement)

add_executable(validate_measurement_xml_export tests/validate_measurement_xml_export.cpp)
target_link_libraries(validate_measurement_xml_export PRIVATE vibra_portable)
add_test(NAME portable_measurement_xml_export_vectors
         COMMAND validate_measurement_xml_export)

add_executable(validate_f6f9_aggregation tests/validate_f6f9_aggregation.cpp)
target_link_libraries(validate_f6f9_aggregation PRIVATE vibra_portable)
add_test(NAME portable_f6f9_aggregation_vectors
         COMMAND validate_f6f9_aggregation)

add_executable(validate_f6f9_timed_statistics tests/validate_f6f9_timed_statistics.cpp)
target_link_libraries(validate_f6f9_timed_statistics PRIVATE vibra_portable)
add_test(NAME portable_f6f9_timed_statistics_vectors
         COMMAND validate_f6f9_timed_statistics)

add_executable(validate_period_stream tests/validate_period_stream.cpp)
target_link_libraries(validate_period_stream PRIVATE vibra_portable)
add_test(NAME native_bgr_to_procdt_stream
         COMMAND validate_period_stream ${CMAKE_CURRENT_SOURCE_DIR}/testdata)

add_executable(validate_f1x tests/validate_f1x.cpp)
target_link_libraries(validate_f1x PRIVATE vibra_portable)
add_test(NAME native_f1x_default_kernel
         COMMAND validate_f1x ${CMAKE_CURRENT_SOURCE_DIR}/testdata)

add_executable(validate_f1x_engine_stream tests/validate_f1x_engine_stream.cpp)
target_link_libraries(validate_f1x_engine_stream PRIVATE vibra_portable)
add_test(NAME native_f1x_raw_bgr_stream
         COMMAND validate_f1x_engine_stream ${CMAKE_CURRENT_SOURCE_DIR}/testdata)

add_executable(validate_f1x_spectrum_stream tests/validate_f1x_spectrum_stream.cpp)
target_link_libraries(validate_f1x_spectrum_stream PRIVATE vibra_portable)
add_test(NAME native_f1x_raw_bgr_to_f5x_stream
         COMMAND validate_f1x_spectrum_stream ${CMAKE_CURRENT_SOURCE_DIR}/testdata)

add_executable(validate_default_stream tests/validate_default_stream.cpp)
target_link_libraries(validate_default_stream PRIVATE vibra_portable)
add_test(NAME native_default_shared_stream
         COMMAND validate_default_stream ${CMAKE_CURRENT_SOURCE_DIR}/testdata)

add_executable(validate_aura_record tests/validate_aura_record.cpp)
target_link_libraries(validate_aura_record PRIVATE vibra_portable)
add_test(NAME native_aura_row_export_adapter
         COMMAND validate_aura_record ${CMAKE_CURRENT_SOURCE_DIR}/testdata)

add_executable(validate_aura_record_layout tests/validate_aura_record_layout.cpp)
target_link_libraries(validate_aura_record_layout PRIVATE vibra_portable)
add_test(NAME native_aura_row_scalar_layout
         COMMAND validate_aura_record_layout ${CMAKE_CURRENT_SOURCE_DIR}/testdata)

add_executable(validate_engine_clock tests/validate_engine_clock.cpp)
target_link_libraries(validate_engine_clock PRIVATE vibra_portable)
add_test(NAME native_engine_frame_clock
         COMMAND validate_engine_clock ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_engine_clock_vectors.tsv)

add_executable(validate_timed_default_stream tests/validate_timed_default_stream.cpp)
target_link_libraries(validate_timed_default_stream PRIVATE vibra_portable)
add_test(NAME native_ticks_to_default_stream
         COMMAND validate_timed_default_stream ${CMAKE_CURRENT_SOURCE_DIR}/testdata)

add_executable(validate_platform_clock tests/validate_platform_clock.cpp)
target_link_libraries(validate_platform_clock PRIVATE vibra_portable)
add_test(NAME host_monotonic_clock_adapter COMMAND validate_platform_clock)

add_executable(validate_native_mask tests/validate_native_mask.cpp)
target_link_libraries(validate_native_mask PRIVATE vibra_portable)
add_test(NAME native_upstream_mask_routines
         COMMAND validate_native_mask ${CMAKE_CURRENT_SOURCE_DIR}/testdata)

add_executable(validate_upstream_widen tests/validate_upstream_widen.cpp)
target_link_libraries(validate_upstream_widen PRIVATE vibra_portable)
add_test(NAME native_upstream_mono8_widen
         COMMAND validate_upstream_widen ${CMAKE_CURRENT_SOURCE_DIR}/testdata)

add_executable(validate_upstream_narrow tests/validate_upstream_narrow.cpp)
target_link_libraries(validate_upstream_narrow PRIVATE vibra_portable)
add_test(NAME native_upstream_f32_low16_narrow
         COMMAND validate_upstream_narrow ${CMAKE_CURRENT_SOURCE_DIR}/testdata)

add_executable(validate_upstream_numeric tests/validate_upstream_numeric.cpp)
target_link_libraries(validate_upstream_numeric PRIVATE vibra_portable)
add_test(NAME native_upstream_round_fullwidth_histogram
         COMMAND validate_upstream_numeric ${CMAKE_CURRENT_SOURCE_DIR}/testdata)

add_executable(validate_upstream_shape tests/validate_upstream_shape.cpp)
target_link_libraries(validate_upstream_shape PRIVATE vibra_portable)
add_test(NAME native_upstream_shape_response
         COMMAND validate_upstream_shape ${CMAKE_CURRENT_SOURCE_DIR}/testdata)

add_executable(validate_upstream_gaussian tests/validate_upstream_gaussian.cpp)
target_link_libraries(validate_upstream_gaussian PRIVATE vibra_portable)
add_test(NAME native_upstream_gaussian_kernel
         COMMAND validate_upstream_gaussian ${CMAKE_CURRENT_SOURCE_DIR}/testdata)

add_executable(validate_upstream_gaussian_sample tests/validate_upstream_gaussian_sample.cpp)
target_link_libraries(validate_upstream_gaussian_sample PRIVATE vibra_portable)
add_test(NAME native_upstream_weighted_sample
         COMMAND validate_upstream_gaussian_sample ${CMAKE_CURRENT_SOURCE_DIR}/testdata)

add_executable(validate_upstream_profile_summary tests/validate_upstream_profile_summary.cpp)
target_link_libraries(validate_upstream_profile_summary PRIVATE vibra_portable)
add_test(NAME native_upstream_shifted_profile_summary
         COMMAND validate_upstream_profile_summary ${CMAKE_CURRENT_SOURCE_DIR}/testdata)

add_executable(validate_upstream_triplet tests/validate_upstream_triplet.cpp)
target_link_libraries(validate_upstream_triplet PRIVATE vibra_portable)
add_test(NAME native_upstream_triplet_replication
         COMMAND validate_upstream_triplet ${CMAKE_CURRENT_SOURCE_DIR}/testdata)

add_executable(validate_upstream_aura_threshold tests/validate_upstream_aura_threshold.cpp)
target_link_libraries(validate_upstream_aura_threshold PRIVATE vibra_portable)
add_test(NAME native_aura_threshold_matrix
         COMMAND validate_upstream_aura_threshold ${CMAKE_CURRENT_SOURCE_DIR}/testdata)

add_executable(validate_upstream_aura_grid_average tests/validate_upstream_aura_grid_average.cpp)
target_link_libraries(validate_upstream_aura_grid_average PRIVATE vibra_portable)
add_test(NAME native_aura_grid_average
         COMMAND validate_upstream_aura_grid_average ${CMAKE_CURRENT_SOURCE_DIR}/testdata)

add_executable(validate_upstream_aura_interior_centroid tests/validate_upstream_aura_interior_centroid.cpp)
target_link_libraries(validate_upstream_aura_interior_centroid PRIVATE vibra_portable)
add_test(NAME native_aura_interior_column_centroid
         COMMAND validate_upstream_aura_interior_centroid ${CMAKE_CURRENT_SOURCE_DIR}/testdata)

add_executable(validate_upstream_float_hist tests/validate_upstream_float_hist.cpp)
target_link_libraries(validate_upstream_float_hist PRIVATE vibra_portable)
add_test(NAME native_upstream_float_histogram
         COMMAND validate_upstream_float_hist ${CMAKE_CURRENT_SOURCE_DIR}/testdata)

add_executable(validate_upstream_signed_spread tests/validate_upstream_signed_spread.cpp)
target_link_libraries(validate_upstream_signed_spread PRIVATE vibra_portable)
add_test(NAME native_upstream_signed_spread
         COMMAND validate_upstream_signed_spread ${CMAKE_CURRENT_SOURCE_DIR}/testdata)

add_executable(validate_upstream_float_threshold_mask tests/validate_upstream_float_threshold_mask.cpp)
target_link_libraries(validate_upstream_float_threshold_mask PRIVATE vibra_portable)
add_test(NAME native_upstream_float_threshold_mask
         COMMAND validate_upstream_float_threshold_mask ${CMAKE_CURRENT_SOURCE_DIR}/testdata)

add_executable(validate_upstream_nonzero_columns tests/validate_upstream_nonzero_columns.cpp)
target_link_libraries(validate_upstream_nonzero_columns PRIVATE vibra_portable)
add_test(NAME native_upstream_nonzero_columns
         COMMAND validate_upstream_nonzero_columns ${CMAKE_CURRENT_SOURCE_DIR}/testdata)

add_executable(validate_upstream_nonzero_rows tests/validate_upstream_nonzero_rows.cpp)
target_link_libraries(validate_upstream_nonzero_rows PRIVATE vibra_portable)
add_test(NAME native_upstream_nonzero_rows
         COMMAND validate_upstream_nonzero_rows ${CMAKE_CURRENT_SOURCE_DIR}/testdata)

add_executable(validate_upstream_interior_gap tests/validate_upstream_interior_gap.cpp)
target_link_libraries(validate_upstream_interior_gap PRIVATE vibra_portable)
add_test(NAME native_upstream_interior_gap
         COMMAND validate_upstream_interior_gap ${CMAKE_CURRENT_SOURCE_DIR}/testdata)

add_executable(validate_upstream_pair_ramp tests/validate_upstream_pair_ramp.cpp)
target_link_libraries(validate_upstream_pair_ramp PRIVATE vibra_portable)
add_test(NAME native_upstream_pair_ramp
         COMMAND validate_upstream_pair_ramp ${CMAKE_CURRENT_SOURCE_DIR}/testdata)

add_executable(validate_upstream_sliding_mean tests/validate_upstream_sliding_mean.cpp)
target_link_libraries(validate_upstream_sliding_mean PRIVATE vibra_portable)
add_test(NAME native_upstream_sliding_mean
         COMMAND validate_upstream_sliding_mean ${CMAKE_CURRENT_SOURCE_DIR}/testdata)

add_executable(validate_upstream_weighted_center tests/validate_upstream_weighted_center.cpp)
target_link_libraries(validate_upstream_weighted_center PRIVATE vibra_portable)
add_test(NAME native_upstream_weighted_center
         COMMAND validate_upstream_weighted_center ${CMAKE_CURRENT_SOURCE_DIR}/testdata)

add_executable(validate_upstream_nonzero_erosion tests/validate_upstream_nonzero_erosion.cpp)
target_link_libraries(validate_upstream_nonzero_erosion PRIVATE vibra_portable)
add_executable(validate_upstream_zero_neighbor_mark tests/validate_upstream_zero_neighbor_mark.cpp)
target_link_libraries(validate_upstream_zero_neighbor_mark PRIVATE vibra_portable)
add_executable(validate_upstream_neighbor_pruning tests/validate_upstream_neighbor_pruning.cpp)
target_link_libraries(validate_upstream_neighbor_pruning PRIVATE vibra_portable)

# These three validators replace the executable's global operator new to force
# allocation failure. That interposition covers the static library but cannot
# intercept allocations inside a Windows DLL (separate CRT heap dispatch).
# Keep them registered for the static build; the shared package is exercised
# by the remaining numerical suites and by the installed-package consumer.
if(NOT BUILD_SHARED_LIBS)
    add_test(NAME native_upstream_nonzero_erosion
             COMMAND validate_upstream_nonzero_erosion ${CMAKE_CURRENT_SOURCE_DIR}/testdata)
    add_test(NAME native_upstream_zero_neighbor_mark
             COMMAND validate_upstream_zero_neighbor_mark ${CMAKE_CURRENT_SOURCE_DIR}/testdata)
    add_test(NAME native_upstream_neighbor_pruning
             COMMAND validate_upstream_neighbor_pruning ${CMAKE_CURRENT_SOURCE_DIR}/testdata)
endif()

add_executable(validate_upstream_weighted_state tests/validate_upstream_weighted_state.cpp)
target_link_libraries(validate_upstream_weighted_state PRIVATE vibra_portable)
add_test(NAME native_upstream_weighted_state
         COMMAND validate_upstream_weighted_state ${CMAKE_CURRENT_SOURCE_DIR}/testdata/native_upstream_weighted_state_vectors.tsv)

# Concurrency evidence uses the host thread library only in this test.  The
# numerical library itself gains no threading or synchronization dependency.
add_executable(validate_concurrency_contract tests/validate_concurrency_contract.cpp)
target_link_libraries(validate_concurrency_contract PRIVATE
                      vibra_portable Threads::Threads)
add_test(NAME concurrency_contract COMMAND validate_concurrency_contract)

add_executable(validate_allocation_recovery tests/validate_allocation_recovery.cpp)
target_link_libraries(validate_allocation_recovery PRIVATE vibra_portable)
if(NOT BUILD_SHARED_LIBS)
    add_test(NAME allocation_recovery COMMAND validate_allocation_recovery)
endif()

add_executable(validate_lifecycle_limits tests/validate_lifecycle_limits.cpp)
target_link_libraries(validate_lifecycle_limits PRIVATE vibra_portable)
add_test(NAME lifecycle_limits COMMAND validate_lifecycle_limits)

add_executable(validate_object_lifecycle tests/validate_object_lifecycle.cpp)
target_link_libraries(validate_object_lifecycle PRIVATE vibra_portable)
add_test(NAME object_lifecycle COMMAND validate_object_lifecycle)

# Integration driver, not a native numerical validator and not a CTest case.
add_executable(vibra_offline_metrics tools/vibra_offline_metrics.cpp)
target_link_libraries(vibra_offline_metrics PRIVATE vibra_portable)
add_executable(vibra_live_metrics tools/vibra_live_metrics.cpp)
target_link_libraries(vibra_live_metrics PRIVATE vibra_portable)

# C-group packaging: install the library and its headers, and expose a CMake
# package for external consumers. This is distribution plumbing, not a claim
# of a stable public SDK ABI (R08 remains open).
include(CMakePackageConfigHelpers)
set(VIBRA_PACKAGE_INSTALL_DIR "${CMAKE_INSTALL_LIBDIR}/cmake/vibra_portable")

install(TARGETS vibra_portable
        EXPORT vibra_portableTargets
        ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}" COMPONENT Development
        LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}"
                COMPONENT Runtime NAMELINK_COMPONENT Development
        RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}" COMPONENT Runtime)
install(DIRECTORY include/vibra
        DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}" COMPONENT Development)
install(EXPORT vibra_portableTargets
        FILE vibra_portableTargets.cmake
        NAMESPACE vibra::
        DESTINATION "${VIBRA_PACKAGE_INSTALL_DIR}")
configure_package_config_file(
        cmake/vibra_portableConfig.cmake.in
        "${CMAKE_CURRENT_BINARY_DIR}/vibra_portableConfig.cmake"
        INSTALL_DESTINATION "${VIBRA_PACKAGE_INSTALL_DIR}")
write_basic_package_version_file(
        "${CMAKE_CURRENT_BINARY_DIR}/vibra_portableConfigVersion.cmake"
        VERSION "${PROJECT_VERSION}"
        COMPATIBILITY SameMajorVersion)
install(FILES
        "${CMAKE_CURRENT_BINARY_DIR}/vibra_portableConfig.cmake"
        "${CMAKE_CURRENT_BINARY_DIR}/vibra_portableConfigVersion.cmake"
        DESTINATION "${VIBRA_PACKAGE_INSTALL_DIR}")
