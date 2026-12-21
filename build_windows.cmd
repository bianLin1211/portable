@echo off
setlocal
cd /d "%~dp0"
call "D:\softWare\VSBuildTools2022\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
if not exist build mkdir build
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /Iinclude src\histogram.cpp tests\validate_native.cpp /Fe:build\validate_native.exe /Fo:build\
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /Iinclude src\histogram.cpp src\derived.cpp tests\validate_derived.cpp /Fe:build\validate_derived.exe /Fo:build\
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /Iinclude src\aura.cpp tests\validate_aura.cpp /Fe:build\validate_aura.exe /Fo:build\
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /Iinclude src\aura.cpp tests\validate_comfort.cpp /Fe:build\validate_comfort.exe /Fo:build\
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /Iinclude src\aura.cpp tests\validate_anger.cpp /Fe:build\validate_anger.exe /Fo:build\
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /Iinclude src\histogram.cpp src\aura.cpp tests\validate_width_histogram.cpp /Fe:build\validate_width_histogram.exe /Fo:build\
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /Iinclude src\frame.cpp tests\validate_frame.cpp /Fe:build\validate_frame.exe /Fo:build\
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /Iinclude src\frame.cpp tests\validate_luminance.cpp /Fe:build\validate_luminance.exe /Fo:build\
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /Iinclude src\aura_front.cpp tests\validate_aura_front.cpp /Fe:build\validate_aura_front.exe /Fo:build\
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /Iinclude src\spectrum.cpp tests\validate_spectrum.cpp /Fe:build\validate_spectrum.exe /Fo:build\
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /Iinclude src\spectrum.cpp src\frame_spectrum.cpp tests\validate_frame_spectrum.cpp /Fe:build\validate_frame_spectrum.exe /Fo:build\
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /Iinclude src\spectrum.cpp src\frame_spectrum.cpp tests\validate_frequency_histogram.cpp /Fe:build\validate_frequency_histogram.exe /Fo:build\
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /Iinclude tests\validate_fft_twiddles.cpp /Fe:build\validate_fft_twiddles.exe /Fo:build\
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /Iinclude src\period_stats.cpp tests\validate_period_stats.cpp /Fe:build\validate_period_stats.exe /Fo:build\
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /Iinclude src\frame.cpp src\f1x.cpp src\period_stats.cpp tests\validate_period_stream.cpp /Fe:build\validate_period_stream.exe /Fo:build\
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /Iinclude src\f1x.cpp tests\validate_f1x.cpp /Fe:build\validate_f1x.exe /Fo:build\
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /Iinclude src\f1x.cpp tests\validate_f1x_roi.cpp /Fe:build\validate_f1x_roi.exe /Fo:build\
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /Iinclude src\f1x.cpp tests\validate_f1x_roi_threshold_scale.cpp /Fe:build\validate_f1x_roi_threshold_scale.exe /Fo:build\
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /Iinclude src\f1x.cpp tests\validate_f1x_threshold_scale.cpp /Fe:build\validate_f1x_threshold_scale.exe /Fo:build\
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /Iinclude src\frame.cpp src\f1x.cpp tests\validate_f1x_engine_stream.cpp /Fe:build\validate_f1x_engine_stream.exe /Fo:build\
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /Iinclude src\frame.cpp src\f1x.cpp src\f1x_ring.cpp src\spectrum.cpp src\frame_spectrum.cpp tests\validate_f1x_spectrum_stream.cpp /Fe:build\validate_f1x_spectrum_stream.exe /Fo:build\
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /Iinclude src\frame.cpp src\f1x.cpp src\f1x_ring.cpp src\spectrum.cpp src\frame_spectrum.cpp src\period_stats.cpp src\default_stream.cpp tests\validate_default_stream.cpp /Fe:build\validate_default_stream.exe /Fo:build\
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /Iinclude src\engine_clock.cpp tests\validate_engine_clock.cpp /Fe:build\validate_engine_clock.exe /Fo:build\
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /Iinclude src\frame.cpp src\f1x.cpp src\f1x_ring.cpp src\spectrum.cpp src\frame_spectrum.cpp src\period_stats.cpp src\default_stream.cpp src\engine_clock.cpp src\timed_default_stream.cpp tests\validate_timed_default_stream.cpp /Fe:build\validate_timed_default_stream.exe /Fo:build\
if errorlevel 1 exit /b 1
build\validate_native.exe testdata\native_hist_vectors.tsv
if errorlevel 1 exit /b 1
build\validate_derived.exe testdata\native_derived_vectors.tsv
if errorlevel 1 exit /b 1
build\validate_aura.exe testdata\native_aura_vectors.tsv
if errorlevel 1 exit /b 1
build\validate_comfort.exe testdata\native_comfort_vectors.tsv
if errorlevel 1 exit /b 1
build\validate_anger.exe testdata\native_anger_vectors.tsv
if errorlevel 1 exit /b 1
build\validate_width_histogram.exe testdata\native_aura_hist_vectors.tsv
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /Iinclude src\aura_record.cpp tests\validate_aura_record.cpp /Fe:build\validate_aura_record.exe /Fo:build\
if errorlevel 1 exit /b 1
build\validate_aura_record.exe testdata
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /Iinclude src\aura_record.cpp tests\validate_aura_record_layout.cpp /Fe:build\validate_aura_record_layout.exe /Fo:build\
if errorlevel 1 exit /b 1
build\validate_aura_record_layout.exe testdata
if errorlevel 1 exit /b 1
build\validate_frame.exe testdata\native_source_snapshot.bgr testdata\input_f2_900.bgr testdata\input_f2_900.bgr testdata\native_mono8_gray.bgr testdata\input_color_f1.bgr testdata\native_mono8_color.bgr
if errorlevel 1 exit /b 1
build\validate_luminance.exe testdata\input_gray_f0.bgr testdata\native_luminance_gray_f0.f32 testdata\input_color_f1.bgr testdata\native_luminance_color_f1.f32
if errorlevel 1 exit /b 1
build\validate_aura_front.exe testdata
if errorlevel 1 exit /b 1
build\validate_spectrum.exe testdata\native_fft_ratio_vectors.tsv
if errorlevel 1 exit /b 1
build\validate_frame_spectrum.exe testdata\native_frame_spectrum_vectors.tsv
if errorlevel 1 exit /b 1
build\validate_fft_twiddles.exe testdata\native_fft_twiddles.tsv
if errorlevel 1 exit /b 1
build\validate_frequency_histogram.exe testdata\native_frequency_histogram_vectors.tsv
if errorlevel 1 exit /b 1
build\validate_period_stats.exe testdata\native_period_vectors.tsv
if errorlevel 1 exit /b 1
build\validate_period_stream.exe testdata
if errorlevel 1 exit /b 1
build\validate_f1x.exe testdata
if errorlevel 1 exit /b 1
build\validate_f1x_roi.exe testdata
if errorlevel 1 exit /b 1
build\validate_f1x_roi_threshold_scale.exe testdata
if errorlevel 1 exit /b 1
build\validate_f1x_threshold_scale.exe testdata
if errorlevel 1 exit /b 1
build\validate_f1x_engine_stream.exe testdata
if errorlevel 1 exit /b 1
build\validate_f1x_spectrum_stream.exe testdata
if errorlevel 1 exit /b 1
build\validate_default_stream.exe testdata
if errorlevel 1 exit /b 1
build\validate_engine_clock.exe testdata\native_engine_clock_vectors.tsv
if errorlevel 1 exit /b 1
build\validate_timed_default_stream.exe testdata
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /Iinclude src\frame.cpp src\f1x.cpp src\f1x_ring.cpp src\spectrum.cpp src\frame_spectrum.cpp src\period_stats.cpp src\default_stream.cpp src\engine_clock.cpp src\timed_default_stream.cpp src\platform_clock.cpp tests\validate_platform_clock.cpp /Fe:build\validate_platform_clock.exe /Fo:build\
if errorlevel 1 exit /b 1
build\validate_platform_clock.exe
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /Iinclude src\f1x.cpp tests\validate_f1x_mapped_outputs.cpp /Fe:build\validate_f1x_mapped_outputs.exe /Fo:build\
if errorlevel 1 exit /b 1
build\validate_f1x_mapped_outputs.exe testdata
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /Iinclude src\f1x.cpp tests\validate_f1x_central_rows.cpp /Fe:build\validate_f1x_central_rows.exe /Fo:build\
if errorlevel 1 exit /b 1
build\validate_f1x_central_rows.exe testdata
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /Iinclude src\f1x.cpp tests\validate_f1x_parameters.cpp /Fe:build\validate_f1x_parameters.exe /Fo:build\
if errorlevel 1 exit /b 1
build\validate_f1x_parameters.exe testdata
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /Iinclude src\f1x.cpp tests\validate_f1x_no_contrast.cpp /Fe:build\validate_f1x_no_contrast.exe /Fo:build\
if errorlevel 1 exit /b 1
build\validate_f1x_no_contrast.exe testdata
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /Iinclude src\f1x.cpp tests\validate_f1x_gates.cpp /Fe:build\validate_f1x_gates.exe /Fo:build\
if errorlevel 1 exit /b 1
build\validate_f1x_gates.exe testdata
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /Iinclude src\f1x.cpp tests\validate_f1x_matrix.cpp /Fe:build\validate_f1x_matrix.exe /Fo:build\
if errorlevel 1 exit /b 1
build\validate_f1x_matrix.exe testdata
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /Iinclude src\frame.cpp tests\validate_native_mask.cpp /Fe:build\validate_native_mask.exe /Fo:build\
if errorlevel 1 exit /b 1
build\validate_native_mask.exe testdata
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /Iinclude src\frame.cpp tests\validate_upstream_widen.cpp /Fe:build\validate_upstream_widen.exe /Fo:build\
if errorlevel 1 exit /b 1
build\validate_upstream_widen.exe testdata
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /Iinclude src\frame.cpp tests\validate_upstream_narrow.cpp /Fe:build\validate_upstream_narrow.exe /Fo:build\
if errorlevel 1 exit /b 1
build\validate_upstream_narrow.exe testdata
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /Iinclude src\frame.cpp tests\validate_upstream_bluered.cpp /Fe:build\validate_upstream_bluered.exe /Fo:build\
if errorlevel 1 exit /b 1
build\validate_upstream_bluered.exe testdata
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /Iinclude src\frame.cpp tests\validate_upstream_numeric.cpp /Fe:build\validate_upstream_numeric.exe /Fo:build\
if errorlevel 1 exit /b 1
build\validate_upstream_numeric.exe testdata
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /Iinclude src\shape_response.cpp tests\validate_upstream_shape.cpp /Fe:build\validate_upstream_shape.exe /Fo:build\
if errorlevel 1 exit /b 1
build\validate_upstream_shape.exe testdata
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /Iinclude src\gaussian_kernel.cpp tests\validate_upstream_gaussian.cpp /Fe:build\validate_upstream_gaussian.exe /Fo:build\
if errorlevel 1 exit /b 1
build\validate_upstream_gaussian.exe testdata
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /Iinclude src\gaussian_kernel.cpp src\gaussian_sample.cpp tests\validate_upstream_gaussian_sample.cpp /Fe:build\validate_upstream_gaussian_sample.exe /Fo:build\
if errorlevel 1 exit /b 1
build\validate_upstream_gaussian_sample.exe testdata
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /Iinclude src\profile_summary.cpp tests\validate_upstream_profile_summary.cpp /Fe:build\validate_upstream_profile_summary.exe /Fo:build\
if errorlevel 1 exit /b 1
build\validate_upstream_profile_summary.exe testdata
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /Iinclude src\frame.cpp tests\validate_upstream_triplet.cpp /Fe:build\validate_upstream_triplet.exe /Fo:build\
if errorlevel 1 exit /b 1
build\validate_upstream_triplet.exe testdata
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /Iinclude src\threshold_matrix.cpp tests\validate_upstream_aura_threshold.cpp /Fe:build\validate_upstream_aura_threshold.exe /Fo:build\
if errorlevel 1 exit /b 1
build\validate_upstream_aura_threshold.exe testdata
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /Iinclude src\grid_average.cpp tests\validate_upstream_aura_grid_average.cpp /Fe:build\validate_upstream_aura_grid_average.exe /Fo:build\
if errorlevel 1 exit /b 1
build\validate_upstream_aura_grid_average.exe testdata
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /Iinclude src\aura_interior_centroid.cpp tests\validate_upstream_aura_interior_centroid.cpp /Fe:build\validate_upstream_aura_interior_centroid.exe /Fo:build\
if errorlevel 1 exit /b 1
build\validate_upstream_aura_interior_centroid.exe testdata
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /Iinclude src\histogram.cpp tests\validate_upstream_float_hist.cpp /Fe:build\validate_upstream_float_hist.exe /Fo:build\
if errorlevel 1 exit /b 1
build\validate_upstream_float_hist.exe testdata
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /Iinclude src\signed_spread.cpp tests\validate_upstream_signed_spread.cpp /Fe:build\validate_upstream_signed_spread.exe /Fo:build\
if errorlevel 1 exit /b 1
build\validate_upstream_signed_spread.exe testdata
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /Iinclude src\threshold_mask.cpp tests\validate_upstream_float_threshold_mask.cpp /Fe:build\validate_upstream_float_threshold_mask.exe /Fo:build\
if errorlevel 1 exit /b 1
build\validate_upstream_float_threshold_mask.exe testdata
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /Iinclude src\nonzero_columns.cpp tests\validate_upstream_nonzero_columns.cpp /Fe:build\validate_upstream_nonzero_columns.exe /Fo:build\
if errorlevel 1 exit /b 1
build\validate_upstream_nonzero_columns.exe testdata
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /Iinclude src\nonzero_rows.cpp tests\validate_upstream_nonzero_rows.cpp /Fe:build\validate_upstream_nonzero_rows.exe /Fo:build\
if errorlevel 1 exit /b 1
build\validate_upstream_nonzero_rows.exe testdata
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /Iinclude src\interior_gap.cpp tests\validate_upstream_interior_gap.cpp /Fe:build\validate_upstream_interior_gap.exe /Fo:build\
if errorlevel 1 exit /b 1
build\validate_upstream_interior_gap.exe testdata
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /Iinclude src\pair_ramp.cpp tests\validate_upstream_pair_ramp.cpp /Fe:build\validate_upstream_pair_ramp.exe /Fo:build\
if errorlevel 1 exit /b 1
build\validate_upstream_pair_ramp.exe testdata
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /Iinclude src\sliding_mean.cpp tests\validate_upstream_sliding_mean.cpp /Fe:build\validate_upstream_sliding_mean.exe /Fo:build\
if errorlevel 1 exit /b 1
build\validate_upstream_sliding_mean.exe testdata
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /Iinclude src\weighted_center.cpp tests\validate_upstream_weighted_center.cpp /Fe:build\validate_upstream_weighted_center.exe /Fo:build\
if errorlevel 1 exit /b 1
build\validate_upstream_weighted_center.exe testdata
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /Iinclude src\nonzero_erosion.cpp tests\validate_upstream_nonzero_erosion.cpp /Fe:build\validate_upstream_nonzero_erosion.exe /Fo:build\
if errorlevel 1 exit /b 1
build\validate_upstream_nonzero_erosion.exe testdata
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /Iinclude src\zero_neighbor_mark.cpp tests\validate_upstream_zero_neighbor_mark.cpp /Fe:build\validate_upstream_zero_neighbor_mark.exe /Fo:build\
if errorlevel 1 exit /b 1
build\validate_upstream_zero_neighbor_mark.exe testdata
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /Iinclude src\neighbor_pruning.cpp tests\validate_upstream_neighbor_pruning.cpp /Fe:build\validate_upstream_neighbor_pruning.exe /Fo:build\
if errorlevel 1 exit /b 1
build\validate_upstream_neighbor_pruning.exe testdata
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /Iinclude src\index_state.cpp tests\validate_upstream_weighted_state.cpp /Fe:build\validate_upstream_weighted_state.exe /Fo:build\
if errorlevel 1 exit /b 1
build\validate_upstream_weighted_state.exe testdata\native_upstream_weighted_state_vectors.tsv
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /WX /Iinclude tests\validate_concurrency_contract.cpp src\frame.cpp src\f1x.cpp src\frame_spectrum.cpp src\spectrum.cpp src\period_stats.cpp src\f1x_ring.cpp src\default_stream.cpp src\timed_default_stream.cpp src\engine_clock.cpp /Fe:build\validate_concurrency_contract.exe /Fo:build\
if errorlevel 1 exit /b 1
build\validate_concurrency_contract.exe
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /WX /Iinclude tests\validate_allocation_recovery.cpp src\frame.cpp src\f1x.cpp src\frame_spectrum.cpp src\spectrum.cpp src\period_stats.cpp src\f1x_ring.cpp src\default_stream.cpp src\timed_default_stream.cpp src\engine_clock.cpp /Fe:build\validate_allocation_recovery.exe /Fo:build\
if errorlevel 1 exit /b 1
build\validate_allocation_recovery.exe
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /WX /Iinclude tests\validate_lifecycle_limits.cpp src\frame.cpp src\f1x.cpp src\frame_spectrum.cpp src\spectrum.cpp src\period_stats.cpp src\f1x_ring.cpp src\default_stream.cpp src\timed_default_stream.cpp src\engine_clock.cpp /Fe:build\validate_lifecycle_limits.exe /Fo:build\
if errorlevel 1 exit /b 1
build\validate_lifecycle_limits.exe

cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /WX /Iinclude tests\validate_object_lifecycle.cpp src\frame.cpp src\f1x.cpp src\frame_spectrum.cpp src\spectrum.cpp src\period_stats.cpp src\f1x_ring.cpp src\default_stream.cpp src\timed_default_stream.cpp src\engine_clock.cpp /Fe:build\validate_object_lifecycle.exe /Fo:build\
if errorlevel 1 exit /b 1
build\validate_object_lifecycle.exe
if errorlevel 1 exit /b 1
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /Iinclude tools\vibra_offline_metrics.cpp src\default_stream.cpp src\frame.cpp src\f1x.cpp src\frame_spectrum.cpp src\spectrum.cpp src\period_stats.cpp src\f1x_ring.cpp /Fe:build\vibra_offline_metrics.exe /Fo:build\
if errorlevel 1 exit /b 1
