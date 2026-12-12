// Newlib syscall stubs needed by the .psyn host (libPolySynth) on the Original (MK66).
// Weak, so a platform-provided implementation always wins. Only linked when referenced.

#include <cerrno>
#include <sys/time.h>

extern "C" unsigned long rtc_get(void); // Teensy core RTC (seconds since epoch)

extern "C" __attribute__((weak)) int _gettimeofday(struct timeval* tv, void* /*tz*/)
{
    if (tv == nullptr)
    {
        errno = EINVAL;
        return -1;
    }
    tv->tv_sec = static_cast<time_t>(rtc_get());
    tv->tv_usec = 0;
    return 0;
}
