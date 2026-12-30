# What the remote desktop helper needs to be built inside the Agentino tree on this platform.
# Used by Build/CMake/CMakeLists.txt to decide whether the helper is built along with the agent.
#
# agentino_desktophost_missing_prerequisites(<variable>)
#   Sets <variable> to the list of the missing things (readable text), empty if nothing is missing.

include_guard(GLOBAL)

include(CheckCXXSourceCompiles)

function(agentino_desktophost_missing_prerequisites resultVariable)
	set(missing "")

	if(NOT DEFINED AGENTINODIR)
		get_filename_component(AGENTINODIR "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../../.." ABSOLUTE)
	endif()

	# libdatachannel and the dependencies it builds from its own submodules
	set(libDataChannelDir "${AGENTINODIR}/3rdParty/libdatachannel")
	foreach(subdirectory "." deps/json deps/libjuice deps/libsrtp deps/plog deps/usrsctp)
		if(NOT EXISTS "${libDataChannelDir}/${subdirectory}/CMakeLists.txt")
			list(APPEND missing "the submodule 3rdParty/libdatachannel (git submodule update --init --recursive 3rdParty/libdatachannel)")
			break()
		endif()
	endforeach()

	if(NOT WIN32)
		# std::format of C++20: GCC 13 or newer, or Clang with such a standard library (Apple: macOS 13.3
		# as the deployment target)
		set(CMAKE_CXX_STANDARD 20)
		set(CMAKE_CXX_STANDARD_REQUIRED ON)
		check_cxx_source_compiles("
			#include <format>
			#include <string>
			int main() { std::string text = std::format(\"{}\", 1); return static_cast<int>(text.size()) - 1; }"
			AGENTINO_DESKTOPHOST_HAS_STD_FORMAT)
		if(NOT AGENTINO_DESKTOPHOST_HAS_STD_FORMAT)
			list(APPEND missing "a C++ compiler with std::format (GCC 13 or newer; macOS 13.3 as the deployment target)")
		endif()
	endif()

	if(NOT WIN32 AND NOT APPLE)
		find_package(X11 QUIET)
		set(missingX11 "")
		foreach(component X11 Xext Xfixes Xrandr Xtst Xdamage)
			if(NOT TARGET X11::${component})
				list(APPEND missingX11 "${component}")
			endif()
		endforeach()
		if(missingX11)
			string(REPLACE ";" ", " missingX11 "${missingX11}")
			list(APPEND missing "the development files of X11 (${missingX11})")
		endif()
	endif()

	if(NOT WIN32)
		# libdatachannel takes the OpenSSL of the system here (macOS: of Homebrew): the headers in
		# ImtCore/3rdParty are configured for Windows
		if(APPLE AND NOT OPENSSL_ROOT_DIR)
			foreach(prefix /opt/homebrew/opt/openssl@3 /usr/local/opt/openssl@3)
				if(EXISTS "${prefix}/include/openssl/ssl.h")
					set(OPENSSL_ROOT_DIR "${prefix}")
					break()
				endif()
			endforeach()
		endif()
		if(APPLE)
			# As the helper links it (its CMakeLists.txt): found once, the libraries stay in the cache
			set(OPENSSL_USE_STATIC_LIBS TRUE)
		endif()
		find_package(OpenSSL QUIET)
		if(NOT OPENSSL_FOUND)
			list(APPEND missing "the development files of OpenSSL (macOS: brew install openssl@3)")
		endif()
	endif()

	set(${resultVariable} "${missing}" PARENT_SCOPE)
endfunction()
