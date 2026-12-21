target_sources(nvme_driver PRIVATE
    CompletionQueue.cpp
    Cqe.cpp
    IoSqe.cpp
    NvmeDriver.cpp
    NvmeCtrl.cpp
    RequestHandle.cpp
    Sqe.cpp
    SubmissionQueue.cpp
)

add_subdirectory(dma)