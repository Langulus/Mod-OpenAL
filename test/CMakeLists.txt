add_langulus_test(LangulusModOpenALTest
   SOURCES TestPlayback.cpp
   LIBRARIES Langulus
   DEPENDENCIES LangulusModOpenAL LangulusModArtSound LangulusModFileSystem LangulusModPhysics)
add_dependencies(LangulusModOpenALTest LangulusSoundTestData)
set_tests_properties(LangulusModOpenALTest PROPERTIES ENVIRONMENT "ALSOFT_DRIVERS=null")
