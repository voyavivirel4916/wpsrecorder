cmake_minimum_required(VERSION 3.20)
project(WpsRecorder VERSION 0.6.3 LANGUAGES CXX)
enable_testing()
add_subdirectory(src)
find_package(Python3 COMPONENTS Interpreter REQUIRED)
add_test(NAME argument_contract_no_capture COMMAND "${Python3_EXECUTABLE}"
	"${CMAKE_CURRENT_SOURCE_DIR}/scripts/verify.py" --exe "$<TARGET_FILE:wpsrecorder_cli>"
	--ffmpeg-bin "${FFMPEG_ROOT}/bin" --skip-recording)
add_test(NAME writer_pixels_no_capture COMMAND "${Python3_EXECUTABLE}"
	"${CMAKE_CURRENT_SOURCE_DIR}/scripts/verifywriter.py" --exe "$<TARGET_FILE:recorder_writer_test>"
	--ffmpeg-bin "${FFMPEG_ROOT}/bin")
set_tests_properties(argument_contract_no_capture writer_pixels_no_capture PROPERTIES TIMEOUT 60)

add_test(NAME aac_synthetic_no_capture COMMAND "${Python3_EXECUTABLE}"
	"${CMAKE_CURRENT_SOURCE_DIR}/scripts/verifywriter.py" --exe "$<TARGET_FILE:recorder_writer_test>"
	--ffmpeg-bin "${FFMPEG_ROOT}/bin" --audio)
set_tests_properties(aac_synthetic_no_capture PROPERTIES TIMEOUT 60)
add_test(NAME gui_settings_no_capture COMMAND recorder_gui_test)
set_tests_properties(gui_settings_no_capture PROPERTIES TIMEOUT 30 ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
add_test(NAME media_export_no_capture COMMAND "${Python3_EXECUTABLE}"
	"${CMAKE_CURRENT_SOURCE_DIR}/scripts/verifymedia.py" --exe "$<TARGET_FILE:wpsrecorder_cli>"
	--ffmpeg-bin "${FFMPEG_ROOT}/bin")
set_tests_properties(media_export_no_capture PROPERTIES TIMEOUT 120)
add_test(NAME studio_state_no_capture COMMAND recorder_studio_test)
set_tests_properties(studio_state_no_capture PROPERTIES TIMEOUT 30 ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
add_test(NAME overlay_pixels_no_capture COMMAND recorder_overlay_test)
set_tests_properties(overlay_pixels_no_capture PROPERTIES TIMEOUT 30)
add_test(NAME overlay_ui_no_capture COMMAND recorder_overlay_ui_test)
set_tests_properties(overlay_ui_no_capture PROPERTIES TIMEOUT 30 ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
add_test(NAME subtitle_editor_no_capture COMMAND recorder_subtitle_test)
set_tests_properties(subtitle_editor_no_capture PROPERTIES TIMEOUT 30 ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
add_test(NAME caption_mix_no_capture COMMAND "${Python3_EXECUTABLE}"
	"${CMAKE_CURRENT_SOURCE_DIR}/scripts/verifycaptionmix.py" --exe "$<TARGET_FILE:wpsrecorder_cli>"
	--ffmpeg-bin "${FFMPEG_ROOT}/bin")
set_tests_properties(caption_mix_no_capture PROPERTIES TIMEOUT 120)
