#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

struct uc_struct;

// Executes the supplied PE's original callbacks with the host's engine APIs.
// Calls to other code are stopped before execution and delegated to the host.
class CampaignGuest
{
public:
    struct Region
    {
        uint32_t first;
        uint32_t last;
    };

    using EngineCall = std::function<uint32_t(uint32_t entry, CampaignGuest &, uint32_t args)>;

    CampaignGuest(const std::vector<uint8_t> &image, std::vector<Region> code,
                  EngineCall call);
    ~CampaignGuest();

    CampaignGuest(const CampaignGuest &) = delete;
    CampaignGuest &operator=(const CampaignGuest &) = delete;

    uint32_t run(uint32_t entry);
    uint32_t readWord(uint32_t address) const;
    void writeWord(uint32_t address, uint32_t word);
    void mapData(uint32_t address, uint32_t size);

private:
    struct CloseCPU
    {
        void operator()(uc_struct *cpu) const noexcept;
    };

    void mapImage(const std::vector<uint8_t> &image);
    bool containsCode(uint32_t address) const;
    static void onInstruction(uc_struct *cpu, uint64_t address,
                              uint32_t size, void *data);

    std::unique_ptr<uc_struct, CloseCPU> cpu;
    std::vector<Region> regions;
    EngineCall dispatch;
    uint32_t depth = 0;
    uint32_t instructions = 0;
    uint32_t pending = 0;
};
