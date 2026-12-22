# User Space NVMe Driver (work in progress)

## Dependencies
```
cmake
meson
pkg-config
```

## Features

### Differences from SPDK
- C++ instead of C
- Multiple SQs per CQ
- Interoperability with application-provided threads (instead of creating threads via SPDK)
- (Planned) supports lock-free CQ shared between threads
- (Planned) multiple compile-time options for DMA allocator
- (Planned) coroutine interface

## Usage
Queue groups (CQ + its SQs) are not thread-safe. Queue groups, as well as anything sending requests into these SQs, must all be in the same thread. This ensures, for example, that a request doesn't get deallocated during its callback function.