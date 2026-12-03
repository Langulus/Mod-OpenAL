cmake_minimum_required(VERSION 3.30)
project(LangulusModOpenAL VERSION 1.0.0)

set(LIBTYPE STATIC)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(ALSOFT_UTILS OFF)
set(ALSOFT_EXAMPLES OFF)
set(ALSOFT_TESTS OFF)
set(ALSOFT_INSTALL OFF)
set(ALSOFT_EAX OFF)
set(CMAKE_POLICY_VERSION_MINIMUM 3.13)
set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
fetch_external_module(openal_soft
   GIT_REPOSITORY https://github.com/kcat/openal-soft.git
   GIT_TAG 1.23.1)

add_langulus_mod(LangulusModOpenAL source/OpenAL.cpp)
target_link_libraries(LangulusModOpenAL PRIVATE OpenAL)
target_compile_definitions(LangulusModOpenAL PRIVATE AL_LIBTYPE_STATIC)

if(LANGULUS_OPTION_TESTING)
   add_subdirectory(test)
endif()
