#pragma once

#include "driver/dma/Allocator.h"

#include <array>

namespace nvme_driver::runtime
{

template <RangeAllocationPolicy PolicyT>
struct Config {
    using Policy = PolicyT;
    std::array<size_t, PolicyT::num_size_classes> cache_capacities;

    /***
    the following configures what to support, but not how many threads use each
    ***/
    bool client_submitters;
    bool reactor_submitters; // only use this if there are at least 2. otherwise no point adding a ring in between when you can just get a private sq
    bool client_completers;
    // bool reactor_completers;

    size_t max_num_client_submitters;

    size_t submission_ring_capacity;
};

// one for the channel & one for the inbox
// naming these things was quite a pain. submitter, callback, receiver, inbox, channel, private/shared, etc etc
enum class Agent {
    Client, // this can be one deadicated callback handler thread. the runtime will probably
    Reactor
};

struct ChannelMode {
    Agent submitter;
    Agent completer;
    bool share_completer; // multiple threads on the completer handle
};

template <ChannelMode Mode>
class Channel {
    Submitter<Mode.submitter>& submitter;
    Completer<Mode.completer>& completer;
};

}
