project(agentinogql LANGUAGES CXX)

include(${ACFDIR}/Config/CMake/StaticConfig.cmake)

# CVersionInfoFile reads version.info from the archives of the versions.
include(${IMTCOREDIR}/Config/CMake/Quazip.cmake)
include(${IMTCOREDIR}/Config/CMake/ImtCore.cmake)

ADD_DEFINITIONS(-DUNICODE)
ADD_DEFINITIONS(-D_UNICODE)

