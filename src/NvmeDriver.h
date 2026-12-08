#pragma once

#include <vfn/nvme.h>

#include <utility>

namespace nvme_driver
{

class NvmeDriver {
public:
    NvmeDriver();

    int submitCmd(int qid, bool op_write);

    enum Opcode : uint8_t{
        Flush = 0x00,
        Write = 0x01,
        Read = 0x02
    };

private:
    static int nvme_init_no_shadow_db(struct nvme_ctrl *ctrl, const char *bdf, const struct nvme_ctrl_opts *opts);

    nvme_ctrl ctrl_;
    int curr_qid_;
    uint8_t doorbell_stride_;
};

}