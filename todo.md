plan
1. make single-threaded minimal working stack with https://github.com/SamsungDS/libvfn. use thin wrapper around the library
2. incrementally replace the library with custom C++ from the top down. implement custom queue pairs
3. make it multithreaded and fancy etc