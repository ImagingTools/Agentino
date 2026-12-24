project(AgentinoAgent LANGUAGES CXX)

set(ARXC_CONFIG "${PROJECT_SOURCE_DIR}/../../../Config/Agentino.awc")
set(ARXC_FILES "${PROJECT_SOURCE_DIR}/../${PROJECT_NAME}.acc")
set(ARXC_OUTDIR "${AUX_INCLUDE_DIR}")

if(WIN32)
#	set(CMAKE_WIN32_EXECUTABLE "on")
	set(ACF_CONVERT_FILES "${PROJECT_SOURCE_DIR}/../VC/AgentinoAgent.rc.xtracf")
	set(ACF_CONVERT_REGISTRY "${PROJECT_SOURCE_DIR}/../VC/FileSubstitCopyApp.acc")
	set(ACF_CONVERT_CONFIG "${PROJECT_SOURCE_DIR}/../../../Config/BaseOnly.awc")
	set(RC_FILE "${AUX_INCLUDE_DIR}/${PROJECT_NAME}/AgentinoAgent.rc")
endif()

if(APPLE)
	set(CMAKE_MACOSX_BUNDLE ON)
endif()

include(${ACFDIR}/Config/CMake/CustomBuild.cmake)
include(${ACFDIR}/Config/CMake/ApplicationConfig.cmake)

include(${IMTCOREDIR}/Config/CMake/OpenSSL.cmake)
include(${IMTCOREDIR}/Config/CMake/Quazip.cmake)
include(${ACFDIR}/Config/CMake/DeployQt.cmake)

# The executable needs the DLLs of OpenSSL (linked by OpenSSL.cmake): copied next to it, as in Puma.
if(WIN32 AND NOT USE_FIND_PACKAGE)
	get_target_property(openSslBinDir ${PROJECT_NAME} RUNTIME_OUTPUT_DIRECTORY)
	file(COPY ${OPENSSLDIR}/lib/x64/libcrypto-3-x64.dll DESTINATION ${openSslBinDir})
	file(COPY ${OPENSSLDIR}/lib/x64/libssl-3-x64.dll DESTINATION ${openSslBinDir})
endif()

if(DEFINED WEB_COMPILE AND WEB_COMPILE)
	add_compile_definitions(WEB_COMPILE)
endif()

set(DEPLOY_QT_QML_DIRS "${IMTCOREDIR}/Qml")
deploy_qt(TARGET ${PROJECT_NAME})


ADD_DEFINITIONS(-DUNICODE)
ADD_DEFINITIONS(-D_UNICODE)

target_link_libraries(${PROJECT_NAME} PRIVATE
	agentinoqml
	agentinogql
	AgentinoLoc
	ImtCore::ImtCoreLoc
	AcfSln::iservice
	ImtCore::imtauthgql
	ImtCore::imtauthdb
	ImtCore::imtchatdb
	ImtCore::imtdeskdb
	ImtCore::imtlog
	ImtCore::imtzip
	ImtCore::imtstylecontrolsqml
	ImtCore::imtlicgui
	ImtCore::imtstyle
	ImtCore::imtgui
	ImtCore::imtguigql
	ImtCore::imtauthgui
)
