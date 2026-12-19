#pragma once

#include "Cqe.h"
#include "IoSqe.h"
#include "utils/types.h"

namespace nvme_driver
{

class SubmissionQueue;

struct Request {
    enum class State {
        Free, // sqe & cqe invalid
        Pending, // sent by caller. sqe & cqe invalid
        InFlight, // used by device. cqe invalid
        Orphan, // driver abandoned it due to e.g. timeout. device is still trying to request it. sq frees it in complete()
        Callback // used by callback function (caller handling)
    };

    IoSqe sqe;
    Cqe cqe;
    SubmissionQueue* sq; // owner
    Time timestamp; // submission time
    State state;
};

}