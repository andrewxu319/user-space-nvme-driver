/**
 * reactor = i/o thread. owns one or more queue groups
 * 2 submission modes: via dedicated sqs or via a shared sq, managed by the reactor, through mpsc (or multiple spsc?) queues
 * 2 completion modes: either reactor sends completed requests back via 1 spsc per thread, or have another completion thread poll the cq & run callback functions
 * * logical consequence: have a setting for multiple completion threads, maybe mapping channel id to completion thread
 * * logical consequence: map every channel to its own application (submitter) thread => effectively identical as 1 spsc per thread
 * * decide who reaps the cq
 *
 * update: thought more about it. this boils down to 2 configurations for each channel: who submits the sqs (application thread or reactor) and who runs the callback functions (reactor, application thread, or some other thread). the reactor thread always polls the cq
 * and so this is really just { submission, callback } x { reactor, another thread }
 *
 * planning for deferred callbacks (on another thread): have a makeCallback() function that produces a Callback that pushes the original Callback onto a ring
 */

/**
 * fancy todo's:
 * * in makeChannel(), check channel mode against config to make sure mode is valid at compile time
 */

#pragma once

#include "driver/NvmeDriver.h"
#include "driver/dma/Cache.h"
#include "memory_"
#include "runtime/Channel.h"
#include "runtime/Config.h"

namespace nvme_driver::runtime
{

// Config is a type deduced with ctad. Config is the actual config object
template <Config config>
class Reactor {
    using ConfigT = decltype(config);
    using PolicyT = typename ConfigT::Policy;

    // 2 callback layers: outer callback called in reap() that pushes the inner callback (the actual client callback) into the completor queue. we'll call them "reap callback" and "client callback"


public:
    explicit Reactor(NvmeDriver& driver, dma::Allocator<PolicyT>& allocator);

    template <Agent A>
    Submitter<A> makeSubmitter();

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
