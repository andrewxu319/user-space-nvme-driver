#include "tests.h"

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

    testing::Tests tests{ bdf };

    tests.testFlush();
    tests.testWriteReadOneBlock();
    tests.testWriteReadMultiPage();
    
    return 0;
}