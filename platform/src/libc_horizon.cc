#include <time.h>
#include <unistd.h>

#include <cstdint>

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

// Conversion from a UTC struct tm to time_t. STFS FAT timestamps are UTC
// (decode_fat_timestamp in vfs/devices/stfs_xbox.h), and newlib has no
// timegm(). The days-from-civil algorithm is Howard Hinnant's, valid for the
// 1980-2107 FAT range and well beyond.
extern "C" time_t timegm(struct tm* tm) {
  int64_t year = int64_t(tm->tm_year) + 1900;
  const unsigned month = static_cast<unsigned>(tm->tm_mon) + 1;
  const unsigned day = static_cast<unsigned>(tm->tm_mday);
  year -= month <= 2;
  const int64_t era = (year >= 0 ? year : year - 399) / 400;
  const unsigned year_of_era = static_cast<unsigned>(year - era * 400);
  const unsigned day_of_year =
      (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
  const unsigned day_of_era =
      year_of_era * 365 + year_of_era / 4 - year_of_era / 100 + day_of_year;
  const int64_t days =
      era * 146097 + int64_t(day_of_era) - 719468;
  return static_cast<time_t>(days * 86400 + tm->tm_hour * 3600 +
                             tm->tm_min * 60 + tm->tm_sec);
}
