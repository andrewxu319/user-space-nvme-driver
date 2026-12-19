add_executable(tests main.cpp tests.cpp)

target_link_libraries(tests PRIVATE nvme_driver)