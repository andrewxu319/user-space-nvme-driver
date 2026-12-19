#pragma once

#include "NvmeDriver.h"

#include <string>

namespace nvme_driver::testing
{

class Tests {
public:
    explicit Tests(const std::string& bdf = "0000:01:00.0");

    void testFlush();
    void testWriteReadOneBlock();
    void testWriteReadMultiPage();

private:
    NvmeDriver driver_;
};

}