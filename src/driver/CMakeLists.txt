target_sources(nvme_driver PRIVATE
    CompletionQueue.cpp
    Cqe.cpp
    CqHandle.cpp
    IoSqe.cpp
    NvmeDriver.cpp
    NvmeCtrl.cpp
    Request.cpp
    Sqe.cpp
    SqHandle.cpp
    SubmissionQueue.cpp
)

add_subdirectory(dma)