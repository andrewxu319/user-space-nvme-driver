#pragma once

#include <string>

namespace nvme_driver::testing
{

bool run(bool (&test)(const std::string&), std::string_view test_name, const std::string& bdf);
void resetDriver();

bool testFlush(const std::string& bdf);
bool testWriteReadOneBlock(const std::string& bdf);
bool testWriteReadMultiPage(const std::string& bdf);
bool testAsync(const std::string& bdf);
bool testSqFull(const std::string& bdf);
bool testOrphan(const std::string& bdf);

}