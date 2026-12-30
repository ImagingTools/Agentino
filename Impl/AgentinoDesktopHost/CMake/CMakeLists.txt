# AgentinoDesktopHost: remote desktop helper started by the agent service in the user's session.
# Plain C++ (no Qt, no ACF): a portable core with libdatachannel and a platform layer
# (Windows: Desktop Duplication, Media Foundation H.264, SendInput; Linux: X11 capture and
# XTEST input, OpenH264 loaded at run time; macOS: ScreenCaptureKit, VideoToolbox, Quartz events,
# AppKit, started by launchd as a launch agent).
#
# Builds inside the Agentino tree (Build/CMake/CMakeLists.txt) or standalone:
#   cmake -S Impl/AgentinoDesktopHost/CMake -B <dir> -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake_minimum_required(VERSION 3.21)

# macOS 13.3: ScreenCaptureKit (12.3) and std::format of floating point numbers in libc++ (13.3).
# Set before project(); a tree that includes the helper sets its own.
if(CMAKE_HOST_APPLE AND NOT DEFINED CMAKE_OSX_DEPLOYMENT_TARGET)
	set(CMAKE_OSX_DEPLOYMENT_TARGET "13.3" CACHE STRING "Minimum macOS version")
endif()

project(AgentinoDesktopHost LANGUAGES C CXX)

if(APPLE)
	enable_language(OBJCXX)
	if(CMAKE_OSX_DEPLOYMENT_TARGET AND CMAKE_OSX_DEPLOYMENT_TARGET VERSION_LESS 13.3)
		message(FATAL_ERROR "AgentinoDesktopHost needs macOS 13.3 or newer (CMAKE_OSX_DEPLOYMENT_TARGET is ${CMAKE_OSX_DEPLOYMENT_TARGET})")
	endif()
endif()
if(NOT WIN32 AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS 13)
	message(FATAL_ERROR "AgentinoDesktopHost needs GCC 13 or newer (std::format)")
endif()

get_filename_component(DESKTOPHOST_SOURCE_DIR "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
if(NOT DEFINED AGENTINODIR)
	get_filename_component(AGENTINODIR "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
endif()

set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")

# OpenSSL of the product (ImtCore/3rdParty) on Windows, unless packages come from Conan;
# the one of the system elsewhere (found by libdatachannel).
if(WIN32 AND NOT USE_FIND_PACKAGE)
	if(NOT OPENSSLDIR)
		file(TO_CMAKE_PATH "$ENV{OPENSSLDIR}" OPENSSLDIR)
	endif()
	if(NOT OPENSSLDIR)
		if(NOT IMTCOREDIR)
			file(TO_CMAKE_PATH "$ENV{IMTCOREDIR}" IMTCOREDIR)
		endif()
		if(NOT IMTCOREDIR)
			get_filename_component(IMTCOREDIR "${AGENTINODIR}/../ImtCore" ABSOLUTE)
		endif()
		set(OPENSSLDIR "${IMTCOREDIR}/3rdParty/openssl/3.5")
	endif()
	file(TO_CMAKE_PATH "${OPENSSLDIR}" DESKTOPHOST_OPENSSL_DIR)
	set(DESKTOPHOST_OPENSSL_LIB_DIR "${DESKTOPHOST_OPENSSL_DIR}/lib/x64")
	if(NOT EXISTS "${DESKTOPHOST_OPENSSL_LIB_DIR}/libssl.lib")
		message(FATAL_ERROR "OpenSSL not found in ${DESKTOPHOST_OPENSSL_DIR}; set OPENSSLDIR")
	endif()

	set(OPENSSL_ROOT_DIR "${DESKTOPHOST_OPENSSL_DIR}" CACHE PATH "" FORCE)
	set(OPENSSL_INCLUDE_DIR "${DESKTOPHOST_OPENSSL_DIR}" CACHE PATH "" FORCE)
	set(OPENSSL_SSL_LIBRARY "${DESKTOPHOST_OPENSSL_LIB_DIR}/libssl.lib" CACHE FILEPATH "" FORCE)
	set(OPENSSL_CRYPTO_LIBRARY "${DESKTOPHOST_OPENSSL_LIB_DIR}/libcrypto.lib" CACHE FILEPATH "" FORCE)
	# FindOpenSSL (MSVC) derives the variables above from these ones.
	foreach(config RELEASE DEBUG)
		set(LIB_EAY_${config} "${DESKTOPHOST_OPENSSL_LIB_DIR}/libcrypto.lib" CACHE FILEPATH "" FORCE)
		set(SSL_EAY_${config} "${DESKTOPHOST_OPENSSL_LIB_DIR}/libssl.lib" CACHE FILEPATH "" FORCE)
	endforeach()
endif()

# macOS has no OpenSSL for building: the one of Homebrew (openssl@3), linked statically, so that the
# helper does not need Homebrew where it runs. The headers in ImtCore/3rdParty are configured for Windows.
if(APPLE AND NOT USE_FIND_PACKAGE)
	if(NOT OPENSSL_ROOT_DIR)
		foreach(prefix /opt/homebrew/opt/openssl@3 /usr/local/opt/openssl@3)
			if(EXISTS "${prefix}/include/openssl/ssl.h")
				set(OPENSSL_ROOT_DIR "${prefix}" CACHE PATH "OpenSSL of the helper")
				break()
			endif()
		endforeach()
	endif()
	set(OPENSSL_USE_STATIC_LIBS TRUE)
endif()

# libdatachannel and its dependencies (git submodule 3rdParty/libdatachannel), linked statically.
set(DESKTOPHOST_LIBDATACHANNEL_DIR "${AGENTINODIR}/3rdParty/libdatachannel")
if(NOT EXISTS "${DESKTOPHOST_LIBDATACHANNEL_DIR}/CMakeLists.txt")
	message(FATAL_ERROR "libdatachannel not found: run 'git submodule update --init --recursive 3rdParty/libdatachannel'")
endif()
if(NOT TARGET LibDataChannel::LibDataChannelStatic)
	set(NO_EXAMPLES ON CACHE BOOL "" FORCE)
	set(NO_TESTS ON CACHE BOOL "" FORCE)
	set(NO_WEBSOCKET ON CACHE BOOL "" FORCE)
	add_subdirectory("${DESKTOPHOST_LIBDATACHANNEL_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/libdatachannel" EXCLUDE_FROM_ALL)
endif()
if(NOT TARGET nlohmann_json::nlohmann_json)
	set(JSON_BuildTests OFF CACHE INTERNAL "")
	add_subdirectory("${DESKTOPHOST_LIBDATACHANNEL_DIR}/deps/json" "${CMAKE_CURRENT_BINARY_DIR}/json" EXCLUDE_FROM_ALL)
endif()

# Portable core: the same on every platform (see Platform.h).
set(DESKTOPHOST_SOURCES
	Application.h
	Application.cpp
	Options.h
	Options.cpp
	Log.h
	Clock.h
	Clock.cpp
	Platform.h
	KeyCodes.h
	KeyCodes.cpp
	ImageConvert.h
	ImageConvert.cpp
	H264Bitstream.h
	H264Bitstream.cpp
	SharedLibrary.h
	SharedLibrary.cpp
	OpenH264Encoder.h
	OpenH264Encoder.cpp
	CaptureEncodePipeline.h
	CaptureEncodePipeline.cpp
	FramePacer.h
	FramePacer.cpp
	BitrateControl.h
	BitrateControl.cpp
	StaticRefinement.h
	StaticRefinement.cpp
	H264SliceQp.h
	H264SliceQp.cpp
	PeerSession.h
	PeerSession.cpp
	SessionHub.h
	SessionHub.cpp
	InputInjector.h
	InputInjector.cpp
	StdioChannel.h
	StdioChannel.cpp
	Strings.h
	Strings.cpp
)
# Platform layer of Windows.
set(DESKTOPHOST_WINDOWS_SOURCES
	Windows/WinMain.cpp
	Windows/WinPlatform.cpp
	Windows/WinMainLoop.h
	Windows/WinMainLoop.cpp
	Windows/WinConsentUi.h
	Windows/WinConsentUi.cpp
	Windows/WinText.h
	Windows/ComPtr.h
	Windows/DxgiCapture.h
	Windows/DxgiCapture.cpp
	Windows/GdiCapture.h
	Windows/GdiCapture.cpp
	Windows/VideoConverter.h
	Windows/VideoConverter.cpp
	Windows/H264Encoder.h
	Windows/H264Encoder.cpp
	Windows/MfVideoEncoder.h
	Windows/MfVideoEncoder.cpp
	Windows/InputDesktop.h
	Windows/InputDesktop.cpp
	Windows/WinInputBackend.h
	Windows/WinInputBackend.cpp
	Windows/ConfirmWindow.h
	Windows/ConfirmWindow.cpp
	Windows/SessionBanner.h
	Windows/SessionBanner.cpp
	Windows/ClipboardBridge.h
	Windows/ClipboardBridge.cpp
	Windows/Ui.h
)
# Platform layer of Linux (X11 for now) and the POSIX parts.
set(DESKTOPHOST_LINUX_SOURCES
	Posix/PosixMain.cpp
	Posix/LaunchAgentClient.h
	Posix/LaunchAgentClient.cpp
	Posix/LaunchAgentProtocol.h
	Posix/LaunchAgentProtocol.cpp
	Posix/PosixMainLoop.h
	Posix/PosixMainLoop.cpp
	Linux/LinuxPlatform.cpp
	Linux/X11Capture.h
	Linux/X11Capture.cpp
	Linux/X11InputBackend.h
	Linux/X11InputBackend.cpp
	Linux/X11Clipboard.h
	Linux/X11Clipboard.cpp
)
# Platform layer of macOS (Objective-C++ where the API is Objective-C only) and the POSIX parts.
set(DESKTOPHOST_MAC_SOURCES
	Posix/PosixMain.cpp
	Posix/LaunchAgentClient.h
	Posix/LaunchAgentClient.cpp
	Posix/LaunchAgentProtocol.h
	Posix/LaunchAgentProtocol.cpp
	Mac/MacPlatform.mm
	Mac/MacMainLoop.h
	Mac/MacMainLoop.mm
	Mac/ScreenCaptureKitCapture.h
	Mac/ScreenCaptureKitCapture.mm
	Mac/VideoToolboxEncoder.h
	Mac/VideoToolboxEncoder.cpp
	Mac/CgInputBackend.h
	Mac/CgInputBackend.cpp
	Mac/InputState.h
	Mac/InputState.cpp
	Mac/MacClipboard.h
	Mac/MacClipboard.mm
	Mac/MacConsentUi.h
	Mac/MacConsentUi.mm
)
if(WIN32)
	list(APPEND DESKTOPHOST_SOURCES ${DESKTOPHOST_WINDOWS_SOURCES})
elseif(APPLE)
	list(APPEND DESKTOPHOST_SOURCES ${DESKTOPHOST_MAC_SOURCES})
else()
	list(APPEND DESKTOPHOST_SOURCES ${DESKTOPHOST_LINUX_SOURCES})
endif()
list(TRANSFORM DESKTOPHOST_SOURCES PREPEND "${DESKTOPHOST_SOURCE_DIR}/")
source_group(TREE "${DESKTOPHOST_SOURCE_DIR}" FILES ${DESKTOPHOST_SOURCES})

if(WIN32)
	add_executable(AgentinoDesktopHost WIN32 ${DESKTOPHOST_SOURCES})
else()
	add_executable(AgentinoDesktopHost ${DESKTOPHOST_SOURCES})
endif()

set_target_properties(AgentinoDesktopHost PROPERTIES
	CXX_STANDARD 20
	CXX_STANDARD_REQUIRED ON
)

# Same Bin directory as the Agentino applications (see ApplicationConfig.cmake of ACF).
if(DEFINED AUX_INCLUDE_DIR AND DEFINED TARGETNAME)
	set_target_properties(AgentinoDesktopHost PROPERTIES
		RUNTIME_OUTPUT_DIRECTORY "${AUX_INCLUDE_DIR}/../../../Bin/${CMAKE_BUILD_TYPE}_${TARGETNAME}")
endif()

# Headers of OpenH264 (the library itself is loaded at run time).
target_include_directories(AgentinoDesktopHost PRIVATE "${AGENTINODIR}/3rdParty/openh264/include")

target_link_libraries(AgentinoDesktopHost PRIVATE
	LibDataChannel::LibDataChannelStatic
	nlohmann_json::nlohmann_json
)

if(WIN32)
	target_compile_definitions(AgentinoDesktopHost PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
	target_compile_options(AgentinoDesktopHost PRIVATE /W4 /utf-8 /permissive-)
	target_link_libraries(AgentinoDesktopHost PRIVATE
		d3d11 dxgi
		mfplat mfuuid wmcodecdspuuid
		ws2_32 ole32 winmm comctl32 dwmapi
	)
elseif(APPLE)
	find_package(Threads REQUIRED)
	target_compile_options(AgentinoDesktopHost PRIVATE -Wall -Wextra)
	# The objects of AppKit and ScreenCaptureKit are counted by the compiler.
	set(DESKTOPHOST_OBJCXX_SOURCES ${DESKTOPHOST_SOURCES})
	list(FILTER DESKTOPHOST_OBJCXX_SOURCES INCLUDE REGEX "\\.mm$")
	set_source_files_properties(${DESKTOPHOST_OBJCXX_SOURCES} PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
	target_link_libraries(AgentinoDesktopHost PRIVATE
		"-framework AppKit"
		"-framework ApplicationServices"
		"-framework CoreFoundation"
		"-framework CoreGraphics"
		"-framework CoreMedia"
		"-framework CoreVideo"
		"-framework VideoToolbox"
		"-framework ScreenCaptureKit"
		Threads::Threads
	)

	# The jobs of launchd that start the helper in the sessions (see Posix/LaunchAgentClient.h): the
	# path is where the package puts the helper, next to the agent.
	set(AGENTINO_DESKTOPHOST_INSTALLED_PATH "/Library/Agentino/AgentinoDesktopHost" CACHE STRING "Path of AgentinoDesktopHost on the Macs")
	foreach(job de.imagingtools.agentino.desktophost de.imagingtools.agentino.desktophost.loginwindow)
		configure_file("${DESKTOPHOST_SOURCE_DIR}/Mac/${job}.plist.in" "${CMAKE_CURRENT_BINARY_DIR}/LaunchAgents/${job}.plist" @ONLY)
	endforeach()
else()
	find_package(Threads REQUIRED)
	find_package(X11 REQUIRED)
	foreach(component Xext Xfixes Xrandr Xtst Xdamage)
		if(NOT TARGET X11::${component})
			message(FATAL_ERROR "X11 ${component} development files not found")
		endif()
	endforeach()
	target_compile_options(AgentinoDesktopHost PRIVATE -Wall -Wextra)
	target_link_libraries(AgentinoDesktopHost PRIVATE
		X11::X11 X11::Xext X11::Xfixes X11::Xrandr X11::Xtst X11::Xdamage
		Threads::Threads ${CMAKE_DL_LIBS}
	)
endif()

if(WIN32 AND NOT USE_FIND_PACKAGE)
	# OpenSSL DLLs go next to the executable.
	add_custom_command(TARGET AgentinoDesktopHost POST_BUILD
		COMMAND ${CMAKE_COMMAND} -E copy_if_different
			"${DESKTOPHOST_OPENSSL_LIB_DIR}/libssl-3-x64.dll"
			"${DESKTOPHOST_OPENSSL_LIB_DIR}/libcrypto-3-x64.dll"
			"$<TARGET_FILE_DIR:AgentinoDesktopHost>"
	)
endif()

# Tests of the portable parts that need no screen: key table, image conversion, H.264 bitstream,
# the protocol of the launch agent and the input state of macOS (plain C++, tested everywhere).
option(DESKTOPHOST_BUILD_TESTS "Build AgentinoDesktopHostTests" OFF)
if(DESKTOPHOST_BUILD_TESTS)
	add_executable(AgentinoDesktopHostTests
		"${DESKTOPHOST_SOURCE_DIR}/Tests/DesktopHostTests.cpp"
		"${DESKTOPHOST_SOURCE_DIR}/BitrateControl.cpp"
		"${DESKTOPHOST_SOURCE_DIR}/StaticRefinement.cpp"
		"${DESKTOPHOST_SOURCE_DIR}/H264SliceQp.cpp"
		"${DESKTOPHOST_SOURCE_DIR}/KeyCodes.cpp"
		"${DESKTOPHOST_SOURCE_DIR}/ImageConvert.cpp"
		"${DESKTOPHOST_SOURCE_DIR}/H264Bitstream.cpp"
		"${DESKTOPHOST_SOURCE_DIR}/Posix/LaunchAgentProtocol.cpp"
		"${DESKTOPHOST_SOURCE_DIR}/Mac/InputState.cpp"
	)
	target_link_libraries(AgentinoDesktopHostTests PRIVATE nlohmann_json::nlohmann_json)
	set_target_properties(AgentinoDesktopHostTests PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
	if(MSVC)
		target_compile_options(AgentinoDesktopHostTests PRIVATE /W4 /utf-8 /permissive-)
	else()
		target_compile_options(AgentinoDesktopHostTests PRIVATE -Wall -Wextra)
	endif()
	enable_testing()
	add_test(NAME AgentinoDesktopHostTests COMMAND AgentinoDesktopHostTests)
endif()
