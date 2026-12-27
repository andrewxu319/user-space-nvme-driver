// counterpart to Submitter---interface for threads that handle callbacks

// MAKE THIS COPYABLE

#pragma once

#include "data_structures/ring/Spmc.h"
#include "data_structures/ring/Spsc.h"
#include "runtime/Channel.h"

namespace nvme_driver::runtime
{

template <ChannelMode Mode>
class Completer {
public:
    ;

    using Ring = std::conditional_t<Mode.multiple_completer_threads, data_structures::ring::Spmc, data_structures::ring::Spsc>;
};

}