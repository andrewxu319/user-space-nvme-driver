#include "testing.h"

#include "driver/NvmeDriver.h"

#include <chrono>
#include <print>
#include <string_view>

using namespace nvme_driver;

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
    ::testing::InitGoogleTest(&argc, argv);

    if (argc == 1) {
        nvme_driver::testing::bdf = "0000:00:03.0";
    } else {
        nvme_driver::testing::bdf = argv[1];
    }

    return RUN_ALL_TESTS();
}