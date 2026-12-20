#include "tests.h"

#include "driver/NvmeDriver.h"

#include <cstdio>
#include <chrono>
#include <optional>
#include <print>
#include <string>

using namespace nvme_driver;

/**
 * why not put the tests in a class: that requires either passing member function pointers (which gets very weird) to run() or make run() a template (which is pretty unnecessary)
 * why put driver in an optional: allows for easy reset(), because NvmeDriver is not copyable (some of the members are not copyable) => can't copy a newly constructed temporary object into driver. making it movable is an option but i'm not sure if it makes sense to move a driver
 */

#define RUN_TEST(test) \
    { \
        bool status{ testing::run(testing::test, #test, bdf) }; \
        if (status) { \
            passed++; \
        } else { \
            failed++; \
        } \
    }

int main(int argc, char* argv[]) {
    std::string bdf{};
    if (argc == 1) {
        bdf = "0000:00:03.0";
    } else {
        bdf = argv[1];
    }

    int passed{};
    int failed{};

    // RUN_TEST(testFlush);
    // RUN_TEST(testWriteReadOneBlock);
    // RUN_TEST(testWriteReadMultiPage);
    // RUN_TEST(testAsync);
    // RUN_TEST(testSqFull);
    RUN_TEST(testOrphan);
    
    std::println("Passed: {}", passed);
    std::println("Failed: {}", failed);
    
    return 0;
}