#pragma once

namespace nvme_driver::runtime
{

// one for the channel & one for the inbox
// naming these things was quite a pain. submitter, callback, receiver, inbox, channel, private/shared, etc etc
enum class Agent {
    Client, // this can be one deadicated callback handler thread. the runtime will probably
    Reactor
};

struct ChannelMode {
    Agent submitter;
    Agent completer;
    bool multiple_completer_threads;
};

template <ChannelMode Mode>
class Channel {
    Submitter<Mode.submitter>& submitter;
    Completer<Mode.completer>& completer;
};

}