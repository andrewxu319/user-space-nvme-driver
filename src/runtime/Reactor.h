// reactor = i/o thread. owns one or more queue groups

#pragma once

#include "driver/NvmeDriver.h"
#include "driver/dma/Cache.h"
#include "runtime/Config.h"

namespace nvme_driver::runtime
{

// Config is a type deduced with ctad. config is the actual config object
template <Config config>
class Reactor {
    using ConfigT = decltype(config);
    using PolicyT = typename ConfigT::Policy;

public:
    explicit Reactor(NvmeDriver& driver, dma::Allocator<PolicyT>& allocator);

    void run(); // continuously poll

private:
    NvmeDriver& driver_;
    dma::Cache<PolicyT, config.cache_capacities> cache_;
};

template <Config config>
Reactor<config>::Reactor(NvmeDriver& driver, dma::Allocator<PolicyT>& allocator)
    : driver_{ driver },
      cache_{ allocator } { }

}
