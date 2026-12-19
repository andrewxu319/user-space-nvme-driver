#pragma once

#include "NvmeDriver.h"

#include <string_view>

namespace nvme_driver::testing
{

bool run(bool (&test)(NvmeDriver&), std::string_view test_name, NvmeDriver& driver);
void resetDriver();

bool testFlush(NvmeDriver& driver);
bool testWriteReadOneBlock(NvmeDriver& driver);
bool testWriteReadMultiPage(NvmeDriver& driver);

}