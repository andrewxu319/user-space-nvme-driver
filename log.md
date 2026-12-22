## planning
multiple ways to send commands
- synchronous: `submitIoCmdSync()`
- callback function, `Request` freed by caller
- callback function, `Request` freed by driver
- coroutine (implement a small coroutine interface in driver)

threading models
- basic---compute & io in same thread
- 1:1---1 compute & 1 io thread
- N:1---many compute threads & 1 io thread
implement threading layer for 1:1 and N:1

other stuff
- memory pools for dma, hugepage

## vmware vm
ssh
```
nano ~/.ssh/authorized_keys
```
Paste in

```
ip a
```

## qemu
https://wiki.qemu.org/Hosts/Linux use kvm. debug mode

run
```
& "C:/Program Files/qemu/qemu-system-x86_64.exe" `
  -accel whpx `
  -machine "q35,kernel-irqchip=off" `
  -cpu qemu64,-svm -m 4G -smp 4 `
  -drive file=..\qemu-nvme-driver\nvme-driver.qcow2,format=qcow2,if=virtio `
  -netdev user,id=mgmt,hostfwd=tcp::2222-:22 `
  -device virtio-net-pci,netdev=mgmt `
  -device "intel-iommu" `
  -drive id=nvm-1,file=..\qemu-nvme-driver\nvm-1.img,format=raw,if=none `
  -device "nvme,id=nvme-ctrl-0,serial=deadbeef" `
  -device nvme-ns,id=ns-1,bus=nvme-ctrl-0,drive=nvm-1
  <!-- -display vnc=127.0.0.1:1 -->
```

setup sudo ssh

on boot, bind qemu nvme to vfio-pci (put the 2nd line in `.bashrc` maybe)
```
sudo apt install driverctl
sudo driverctl set-override 0000:00:03.0 vfio-pci
```

reserve hugepages (16 here. change if needed)
```
echo 'vm.nr_hugepages=16' | sudo tee /etc/sysctl.d/80-hugepages.conf
sudo sysctl --system
```
to check:
```
grep -i huge /proc/meminfo
```


## libvfn
### building
```
cd lib/libvfn

meson setup Debug --buildtype=debug --prefix=$HOME/user-space-nvme-driver/lib/libvfn/install/Debug
ninja -C Debug
meson install -C Debug

meson setup Release --buildtype=release --prefix=$HOME/user-space-nvme-driver/lib/libvfn/install/Release
ninja -C Release
meson install -C Release
```

## interesting stuff
raii wrappers
exceptions, exceptions in destructors
templates, concepts
compile time template parameter-conditional class member variables & constructor versions
wrapping c code idiomatically

std::expected. fine to put on hot path
- std::exception is not fine, but still stays in user space

pool allocator
std::construct_at()
std::forward() for in-place construction

weird object lifetime stuff (passing `CommandHandle` around, move-only, raii wrappers)

defensive checks, asserts

pass key pattern for friend access to specific functions

vscode refactoring (variable renaming) is quite nice

placement new for reinterpreting raw buffers into objects / arrays

having as many compile time & debug time checks as possible

making `MemoryRange` fit in register (16 bytes max)
concepts & templates for memory allocators. configurable memory chunk size buckets

different memory allocators for dma
huge pages. multiple possible sizes

`size_class_idx`: memory alignment/padding. taking advantage of extra padding memory

ranges for transformations on constexpr arrays (e.g. sort, but removed)