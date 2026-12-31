#ifndef HOSTDISPLAYDRIVER_H_
#define HOSTDISPLAYDRIVER_H_

// Recording DisplayDriver for the host harness. It behaves like the FT812 display-list memory as
// far as the firmware display stack uses it: two lists, writes go to the back list at a byte
// offset, a swap makes the back list the front one. RAM_G is plain memory that fonts and bitmaps
// are uploaded to. The coprocessor interface is not modelled (the stack draws through captured
// display lists; see DisplayList.h).
#include "DisplayDriver.h"
#include <stdint.h>
#include <string.h>
#include <functional>
#include <vector>

class HostDisplayDriver : public DisplayDriver
{
  public:
    static constexpr uint32_t kRamGBytes = 1024 * 1024;
    static constexpr uint32_t kListWords = 16384;

    HostDisplayDriver()
      : ramG(kRamGBytes, 0)
    {
        memset(lists, 0, sizeof(lists));
    }

    void setPowerState(bool) override {}
    void setBrightness(int) override {}
    void setRotation(int) override {}
    void getImgProps(uint32_t& addr, uint32_t& width, uint32_t& height) override
    {
        addr = width = height = 0;
    }
    uint32_t getDisplayListOffset() override { return 0; }
    void IncCMDOffset(uint16_t) override {}
    void WriteData32(uint32_t) override { ++coprocessorWords; }
    void beginCoProList() override {}
    void beginCoProListNoCheck() override {}
    void endCoProList() override {}
    void awaitCoProEmpty() override {}
    uint8_t isCoProEmpty() override { return 1; }
    void writeDataRAMG(const uint8_t* d, uint32_t n, uint32_t a) override { put(d, n, a); }
    void writeFontRAMG(const uint8_t* d, uint32_t n, uint32_t a) override { put(d, n, a); }
    void readDataRAMG(uint8_t* d, uint32_t n, uint32_t a) override { get(d, n, a); }
    void readBackDataRAMG(uint8_t* d, uint32_t n, uint32_t a) override { get(d, n, a); }
    uint8_t sendString(const char*, uint32_t) override { return 0; }
    void writeDataToCMD(const uint8_t*, uint32_t) override { ++coprocessorWords; }

    void writeDisplayList(uint32_t offset, const uint32_t* words, uint32_t count) override
    {
        uint32_t start = offset / 4;
        for (uint32_t i = 0; i < count && start + i < kListWords; i++)
            lists[back][start + i] = words[i];
        if (start + count > kListWords)
            ++listOverflows;
    }
    void swapDisplayList() override
    {
        front = back;
        back ^= 1;
        ++swaps;
        if (onSwap)
            onSwap(lists[front]);
    }
    bool isDisplayListSwapPending() override { return false; }

    const uint32_t* frontList() const { return lists[front]; }
    const uint8_t* memoryG() const { return ramG.data(); }

    // Called with each list as it becomes the displayed one, so a consumer sees every list in
    // order (bitmap handle bindings set by one list persist for the next, as on the chip).
    std::function<void(const uint32_t*)> onSwap;
    uint32_t swaps = 0;
    uint32_t listOverflows = 0;
    uint32_t coprocessorWords = 0; // coprocessor traffic the harness does not model

  private:
    void put(const uint8_t* d, uint32_t n, uint32_t a)
    {
        if (a + n <= kRamGBytes)
            memcpy(&ramG[a], d, n);
    }
    void get(uint8_t* d, uint32_t n, uint32_t a)
    {
        if (a + n <= kRamGBytes)
            memcpy(d, &ramG[a], n);
    }
    std::vector<uint8_t> ramG;
    uint32_t lists[2][kListWords];
    int front = 0;
    int back = 1;
};

#endif
