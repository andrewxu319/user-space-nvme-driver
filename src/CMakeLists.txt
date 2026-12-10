add_library(nvme_driver CompletionQueue.cpp DmaBuf.cpp NvmeDriver.cpp NvmeCtrl.cpp SubmissionQueue.cpp)

target_include_directories(nvme_driver PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}) # make src/ a default include directory

target_link_libraries(nvme_driver PRIVATE PkgConfig::libvfn)

add_subdirectory(data_structures utils)
