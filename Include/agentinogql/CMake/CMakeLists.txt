project(agentinogql LANGUAGES CXX)

include(${ACFDIR}/Config/CMake/StaticConfig.cmake)

# StaticConfig.cmake globs the sources at configure time only: a source file added later was not compiled
# until CMake was run again (the build ended with unresolved symbols of the new component). The same files
# are globbed with CONFIGURE_DEPENDS here: the build runs CMake again once a source file is added or removed.
file(GLOB agentinogqlSourceFiles CONFIGURE_DEPENDS
	"${PROJECT_SOURCE_DIR}/../*.h"
	"${PROJECT_SOURCE_DIR}/../*.cpp")


# CVersionInfoFile reads version.info from the archives of the versions.
include(${IMTCOREDIR}/Config/CMake/Quazip.cmake)
include(${IMTCOREDIR}/Config/CMake/ImtCore.cmake)

ADD_DEFINITIONS(-DUNICODE)
ADD_DEFINITIONS(-D_UNICODE)

