# User Space NVMe Driver (work in progress)

## Dependencies
```
cmake
meson
pkg-config
```

## Features


## Usage
Queue groups (CQ + its SQs) are not thread-safe. Queue groups, as well as anything sending requests into these SQs, must all be in the same thread. This ensures, for example, that a request doesn't get deallocated during its callback function.