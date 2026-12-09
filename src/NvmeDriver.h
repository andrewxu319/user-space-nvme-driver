#pragma once

#include "NvmeCtrl.h"

#include <vfn/nvme.h>

#include <cstring>
#include <span>
#include <string>
#include <utility>

namespace nvme_driver
{

class NvmeDriver {
public:
    explicit NvmeDriver(const std::string& bdf = "0000:01:00.0"); // bus, device, function

    int submitCmd(int qid, bool op_write);

    enum Opcode : uint8_t{
        Flush = 0x00,
        Write = 0x01,
        Read = 0x02
    };

private:
    NvmeCtrl ctrl_;
    int curr_qid_;
    uint8_t doorbell_stride_;
};

}