file(GLOB dependencies "${SOURCE}/Qt5Core*.dll" "${SOURCE}/Qt5Network*.dll" "${SOURCE}/double-conversion.dll"
	"${SOURCE}/pcre2-16*.dll" "${SOURCE}/zlib*.dll" "${SOURCE}/zstd.dll" "${SOURCE}/icu*.dll"
	"${SOURCE}/libssl*.dll" "${SOURCE}/libcrypto*.dll")
file(GLOB widget_dependencies "${SOURCE}/Qt5Gui*.dll" "${SOURCE}/Qt5Widgets*.dll" "${SOURCE}/Qt5Test*.dll"
	"${SOURCE}/libpng*.dll" "${SOURCE}/harfbuzz*.dll" "${SOURCE}/freetype*.dll" "${SOURCE}/brotli*.dll"
	"${SOURCE}/bz2*.dll" "${SOURCE}/libbz2*.dll" "${SOURCE}/libexpat*.dll")
list(APPEND dependencies ${widget_dependencies})
file(GLOB media_dependencies "${SOURCE}/Qt5Multimedia.dll" "${SOURCE}/Qt5Multimediad.dll"
	"${SOURCE}/Qt5MultimediaWidgets.dll" "${SOURCE}/Qt5MultimediaWidgetsd.dll" "${SOURCE}/Qt5OpenGL*.dll")
list(APPEND dependencies ${media_dependencies})
foreach(dependency IN LISTS dependencies)
	get_filename_component(name "${dependency}" NAME)
	execute_process(COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${dependency}" "${DESTINATION}/${name}"
		COMMAND_ERROR_IS_FATAL ANY)
endforeach()
get_filename_component(prefix "${SOURCE}" DIRECTORY)
file(GLOB media_plugins "${prefix}/plugins/mediaservice/*.dll" "${prefix}/plugins/audio/*.dll")
foreach(plugin IN LISTS media_plugins)
	get_filename_component(group "${plugin}" DIRECTORY)
	get_filename_component(group "${group}" NAME)
	get_filename_component(name "${plugin}" NAME)
	file(MAKE_DIRECTORY "${DESTINATION}/${group}")
	execute_process(COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${plugin}" "${DESTINATION}/${group}/${name}"
		COMMAND_ERROR_IS_FATAL ANY)
endforeach()
get_filename_component(prefix "${SOURCE}" DIRECTORY)
file(GLOB platforms "${prefix}/plugins/platforms/qwindows*.dll" "${prefix}/plugins/platforms/qoffscreen*.dll")
file(MAKE_DIRECTORY "${DESTINATION}/platforms")
foreach(plugin IN LISTS platforms)
	get_filename_component(name "${plugin}" NAME)
	execute_process(COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${plugin}" "${DESTINATION}/platforms/${name}"
		COMMAND_ERROR_IS_FATAL ANY)
endforeach()
