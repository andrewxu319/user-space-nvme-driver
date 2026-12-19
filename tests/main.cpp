#include "CompletionQueue.h"
#include "NvmeDriver.h"
#include "SubmissionQueue.h"
#include "utils/logging.h"

#include <cstdio>
#include <chrono>
#include <string>

using namespace nvme_driver;

int main(int argc, char* argv[]) {
    std::string bdf{};
    if (argc == 1) {
        bdf = "0000:00:03.0";
    } else {
        bdf = argv[1];
    }

    NvmeDriver driver{ bdf };

    auto cqe_expected{ driver.submitIoCmdSync({
        IoSqe::Opcode::Flush,
        Sqe::Psdt::Prp,
        false,
        false,
        1,
        0,
        0,
        0
    }, 1, std::chrono::steady_clock::now() + std::chrono::seconds{ 2 }) };
    assert(cqe_expected);

    logging::printCqe(*cqe_expected);
    
    return 0;
}