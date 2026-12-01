#include <unistd.h>

// newlib declares sysconf() but the devkitA64 build does not provide it, and
// libstdc++'s std::thread::hardware_concurrency() consults it.

extern "C" long sysconf(int name) {
  switch (name) {
#ifdef _SC_PAGESIZE
    case _SC_PAGESIZE:
      return 4096;
#endif
#ifdef _SC_NPROCESSORS_ONLN
    case _SC_NPROCESSORS_ONLN:
      return 3;
#endif
#ifdef _SC_NPROCESSORS_CONF
    case _SC_NPROCESSORS_CONF:
      return 3;
#endif
    default:
      return -1;
  }
}
