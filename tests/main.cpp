#include "dma_tests.h"
#include "driver_tests.h"
#include "runtime_tests.h"

#include "driver/NvmeDriver.h"

#include <chrono>
#include <print>
#include <string>
#include <string_view>

using namespace nvme_driver;

/**
 * why not put the tests in a class: that requires either passing member function pointers (which gets very weird) to run() or make run() a template (which is pretty unnecessary)
 * why put driver in an optional: allows for easy reset(), because NvmeDriver is not copyable (some of the members are not copyable) => can't copy a newly constructed temporary object into driver. making it movable is an option but i'm not sure if it makes sense to move a driver
 */

#define RUN_TEST(test)                                          \
    {                                                           \
        bool status{ testing::run(testing::test, #test, bdf) }; \
        if (status) {                                           \
            passed++;                                           \
        } else {                                                \
            failed++;                                           \
        }                                                       \
    }

namespace nvme_driver::testing
{

bool run(bool (&test)(const std::string&), std::string_view test_name, const std::string& bdf) {
    std::println("Running test: {}", test_name);

    bool result{ test(bdf) };

    std::println("Result: {}", result ? "passed" : "failed");
    std::print("======================\n\n");

    return result;
}

}

int main(int argc, char* argv[]) {
    std::string bdf{ };
    if (argc == 1) {
        bdf = "0000:00:03.0";
    } else {
        bdf = argv[1];
    }

    int passed{ };
    int failed{ };

    RUN_TEST(driver::testFlush);
    RUN_TEST(driver::testWriteReadOneBlock);
    RUN_TEST(driver::testWriteReadMultiPage);
    RUN_TEST(driver::testAsync);
    RUN_TEST(driver::testSqFull);
    RUN_TEST(driver::testOrphan);
    RUN_TEST(dma::testCacheBasic);
    RUN_TEST(dma::testCacheEmptyFull);
    RUN_TEST(runtime::testBasic);
    RUN_TEST(runtime::testClientClient);
    RUN_TEST(runtime::testReactorClient);
    RUN_TEST(runtime::testClientReactor);
    RUN_TEST(runtime::testReactorReactor);
    RUN_TEST(runtime::testClientReactorBatched);
    RUN_TEST(runtime::testReactorReactorBatched);
    // RUN_TEST(runtime::testCompleterQueueFull); // THIS IS SUPPOSED TO THROW AND TERMINATE THE PROGRAM

    std::println("Passed: {}", passed);
    std::println("Failed: {}", failed);

    return 0;
}