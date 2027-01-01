#pragma once

#include <string>

namespace nvme_driver::testing::runtime
{

bool testBasic(const std::string& bdf);
bool testClientClient(const std::string& bdf);
bool testReactorClient(const std::string& bdf);
bool testClientReactor(const std::string& bdf);
bool testReactorReactor(const std::string& bdf);
bool testClientReactorBatched(const std::string& bdf);
bool testReactorReactorBatched(const std::string& bdf);
bool testReactorReactor(const std::string& bdf);
bool testCompleterQueueFull(const std::string& bdf);

}