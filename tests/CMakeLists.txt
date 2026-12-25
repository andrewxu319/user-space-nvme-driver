add_executable(tests main.cpp dma_tests.cpp driver_tests.cpp)

target_link_libraries(tests PRIVATE nvme_driver)