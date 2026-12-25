#pragma once

#include <string>

namespace nvme_driver::testing::dma
{

bool testCacheBasic(const std::string& bdf);
bool testCacheEmptyFull(const std::string& bdf);

}