#pragma once

#include "driver/Callback.h"
#include "driver/Cqe.h"
#include "driver/IoSqe.h"
#include "utils/types.h"

namespace nvme_driver
{

class SubmissionQueue;

struct Request {
    enum class State {
        Free, // sqe & cqe invalid
        Pending, // sent by caller. sqe & cqe invalid
        InFlight, // used by device. cqe invalid
        Orphan, // driver abandoned it due to e.g. timeout or caller exited. device is still trying to request it. sq frees it in complete()
        Callback, // used by callback function (caller handling). if RequestHandle gets destroyed here, the sq frees the Request
        Zombie // callback finished. let ~RequestHandle() free the Request
    };

    IoSqe sqe;
    Cqe cqe;
    Callback callback;
    SubmissionQueue* sq; // owner
    Time timestamp; // submission time
    State state;
};

}