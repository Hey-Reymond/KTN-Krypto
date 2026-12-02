add_executable(ktn_tests
    TestMain.cpp
    WatchdogTests.cpp
    PciIdsTests.cpp
    TelemetryCsvTests.cpp
    CrashEventsTests.cpp
    HwinfoTests.cpp
    BottleneckTests.cpp
    SystemTests.cpp
    SmbiosTests.cpp
    RebarTests.cpp
)
target_link_libraries(ktn_tests PRIVATE ktn_core)

if(MINGW AND KTN_STATIC_RUNTIME)
    target_link_options(ktn_tests PRIVATE -static)
endif()

add_test(NAME ktn_tests COMMAND ktn_tests)
