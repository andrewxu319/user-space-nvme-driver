// TODO: dont template on the entire Config / Channel struct

#pragma once

#include "driver/dma/Allocator.h"

#include <array>

namespace nvme_driver::runtime
{

struct Config {
    /***
    the following configures what to support, but not how many threads use each
    ***/
    bool client_submitters;
    bool reactor_submitters; // only use this if there are at least 2. otherwise no point adding a ring in between when you can just get a private sq
    bool client_completers;
    // bool reactor_completers;

    size_t max_num_client_submitters;
    size_t max_num_client_completers;

    size_t submission_ring_capacity;
    bool submission_ring_mpsc; // as opposed to array of spsc
};

// one for the channel & one for the inbox
// naming these things was quite a pain. submitter, callback, receiver, inbox, channel, private/shared, etc etc
enum class Agent {
    Client, // this can be one deadicated callback handler thread. the runtime will probably
    Reactor
};

struct Channel {
    Agent submitter;
    Agent completer;
    size_t completer_ring_capacity; // MAKE SURE THIS IS BIG ENOUGH. OTHERWISE IT THROWS. maybe find a way to fix later. retry?
    bool share_completer; // multiple threads on the completer handle
};

}
