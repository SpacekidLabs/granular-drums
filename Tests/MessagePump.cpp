// Without JUCE: its Point clashes with the one in the system headers
#include <chrono>
#include <thread>

#if __APPLE__
 #include <CoreFoundation/CoreFoundation.h>
#endif

namespace gdtest
{
void pumpMessages (int);

void pumpMessages (int milliseconds)
{
   #if __APPLE__
    const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds (milliseconds);
    do
        CFRunLoopRunInMode (kCFRunLoopDefaultMode, 0.005, false);
    while (std::chrono::steady_clock::now() < end);
   #else
    std::this_thread::sleep_for (std::chrono::milliseconds (milliseconds));
   #endif
}
}
