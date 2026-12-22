add_executable(tests main.cpp driver_tests.cpp)

target_link_libraries(tests PRIVATE nvme_driver)