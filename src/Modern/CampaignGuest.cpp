#include "CampaignGuest.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <stdexcept>

#include <unicorn/unicorn.h>
#include <unicorn/x86.h>

namespace
{
constexpr uint32_t pageSize = 4096;
constexpr uint32_t maximumImageSize = 32 * 1024 * 1024;
constexpr uint32_t returnAddress = 0x70000000;
constexpr uint32_t stackBase = 0x71000000;
constexpr uint32_t stackFrameSize = 16 * pageSize;
constexpr uint32_t maximumDepth = 16;
constexpr unsigned maximumEngineCalls = 1024;
constexpr unsigned maximumInstructions = 1000000;

void checked(uc_err result)
{
    if (result != UC_ERR_OK)
        throw std::runtime_error(uc_strerror(result));
}

template <typename T>
T imageValue(const std::vector<uint8_t> &bytes, size_t offset)
{
    if (offset > bytes.size() || sizeof(T) > bytes.size() - offset)
        throw std::runtime_error("Truncated original executable");
    T result;
    std::memcpy(&result, bytes.data() + offset, sizeof(result));
    return result;
}

struct SavedCPU
{
    explicit SavedCPU(uc_engine *value) : cpu(value)
    {
        checked(uc_context_alloc(cpu, &context));
        if (auto status = uc_context_save(cpu, context); status != UC_ERR_OK)
        {
            uc_context_free(context);
            checked(status);
        }
    }

    ~SavedCPU()
    {
        uc_context_restore(cpu, context);
        uc_context_free(context);
    }

    uc_engine *cpu;
    uc_context *context = nullptr;
};
}

CampaignGuest::CampaignGuest(const std::vector<uint8_t> &image,
                             std::vector<Region> code,
                             EngineCall call)
    : regions(std::move(code)), dispatch(std::move(call))
{
    std::sort(regions.begin(), regions.end(), [](Region lhs, Region rhs) {
        return lhs.first < rhs.first;
    });
    if (regions.empty() || !dispatch)
        throw std::invalid_argument("Missing callback regions or campaign engine");

    uc_engine *opened = nullptr;
    checked(uc_open(UC_ARCH_X86, UC_MODE_32, &opened));
    cpu.reset(opened);
    mapImage(image);
    checked(uc_mem_map(cpu.get(), stackBase, stackFrameSize * maximumDepth,
                       UC_PROT_READ | UC_PROT_WRITE));
    uc_hook subscription;
    checked(uc_hook_add(cpu.get(), &subscription, UC_HOOK_CODE,
                        reinterpret_cast<void *>(&CampaignGuest::onInstruction),
                        this, 1, 0));
}

CampaignGuest::~CampaignGuest() = default;

void CampaignGuest::CloseCPU::operator()(uc_struct *handle) const noexcept
{
    uc_close(handle);
}

void CampaignGuest::mapImage(const std::vector<uint8_t> &image)
{
    if (image.size() > maximumImageSize || imageValue<uint16_t>(image, 0) != 0x5a4d)
        throw std::runtime_error("Invalid original executable");
    const size_t header = imageValue<uint32_t>(image, 0x3c);
    const size_t optional = header + 24;
    const uint16_t optionalSize = imageValue<uint16_t>(image, header + 20);
    const uint16_t sectionCount = imageValue<uint16_t>(image, header + 6);
    if (imageValue<uint32_t>(image, header) != 0x4550 ||
        imageValue<uint16_t>(image, header + 4) != 0x014c ||
        imageValue<uint16_t>(image, optional) != 0x010b ||
        optionalSize < 60 || sectionCount == 0 || sectionCount > 96)
        throw std::runtime_error("Unsupported original executable header");

    const uint32_t base = imageValue<uint32_t>(image, optional + 28);
    const uint32_t extent = imageValue<uint32_t>(image, optional + 56);
    if (!base || base % pageSize || !extent || extent > maximumImageSize ||
        extent % pageSize || base >= returnAddress || extent > returnAddress - base)
        throw std::runtime_error("Unsupported original image layout");

    checked(uc_mem_map(cpu.get(), base, extent, UC_PROT_READ | UC_PROT_WRITE));
    for (uint16_t index = 0; index < sectionCount; ++index)
    {
        const size_t headerOffset = optional + optionalSize + size_t(index) * 40;
        const uint32_t relativeAddress = imageValue<uint32_t>(image, headerOffset + 12);
        const uint32_t fileSize = imageValue<uint32_t>(image, headerOffset + 16);
        const uint32_t fileOffset = imageValue<uint32_t>(image, headerOffset + 20);
        if (relativeAddress > extent || fileSize > extent - relativeAddress ||
            fileOffset > image.size() || fileSize > image.size() - fileOffset)
            throw std::runtime_error("Original executable section exceeds image");
        if (fileSize)
            checked(uc_mem_write(cpu.get(), base + relativeAddress,
                                 image.data() + fileOffset, fileSize));
    }

    for (size_t index = 0; index < regions.size(); ++index)
    {
        const Region region = regions[index];
        if (region.first < base || region.first >= region.last ||
            region.last > base + extent ||
            (index && regions[index - 1].last > region.first))
            throw std::runtime_error("Invalid original callback region");
        const uint32_t firstPage = region.first & ~(pageSize - 1);
        const uint32_t endPage = (region.last + pageSize - 1) & ~(pageSize - 1);
        checked(uc_mem_protect(cpu.get(), firstPage, endPage - firstPage,
                               UC_PROT_READ | UC_PROT_EXEC));
    }

    // Host ABI entries are intercepted before any instruction executes. Their
    // pages must be fetchable for the emulator to reach the interception hook.
    const uint32_t engineEnd = regions.front().first & ~(pageSize - 1);
    if (engineEnd > base)
        checked(uc_mem_protect(cpu.get(), base, engineEnd - base,
                               UC_PROT_READ | UC_PROT_EXEC));
}

bool CampaignGuest::containsCode(uint32_t address) const
{
    const auto after = std::upper_bound(regions.begin(), regions.end(), address,
        [](uint32_t value, Region region) { return value < region.first; });
    return after != regions.begin() && address < (after - 1)->last;
}

uint32_t CampaignGuest::readWord(uint32_t address) const
{
    uint32_t result = 0;
    checked(uc_mem_read(cpu.get(), address, &result, sizeof(result)));
    return result;
}

void CampaignGuest::writeWord(uint32_t address, uint32_t word)
{
    checked(uc_mem_write(cpu.get(), address, &word, sizeof(word)));
}

void CampaignGuest::mapData(uint32_t address, uint32_t size)
{
    checked(uc_mem_map(cpu.get(), address, size, UC_PROT_READ | UC_PROT_WRITE));
}

void CampaignGuest::onInstruction(uc_struct *cpu, uint64_t address,
                                  uint32_t, void *data)
{
    auto &guest = *static_cast<CampaignGuest *>(data);
    if (++guest.instructions >= maximumInstructions ||
        !guest.containsCode(static_cast<uint32_t>(address)))
    {
        guest.pending = static_cast<uint32_t>(address);
        uc_emu_stop(cpu);
    }
}

uint32_t CampaignGuest::run(uint32_t entry)
{
    if (!containsCode(entry) || depth == maximumDepth)
        throw std::runtime_error("Invalid original callback entry or nesting depth");
    if (depth == 0)
        instructions = 0;

    SavedCPU saved(cpu.get());
    struct RestoreDepth
    {
        uint32_t &depth;
        ~RestoreDepth() { --depth; }
    };
    const uint32_t stackLow = stackBase + depth * stackFrameSize;
    ++depth;
    RestoreDepth restore{depth};
    uint32_t stack = stackLow + stackFrameSize - 32;
    writeWord(stack, returnAddress);
    checked(uc_reg_write(cpu.get(), UC_X86_REG_ESP, &stack));

    uint32_t next = entry;
    unsigned engineCalls = 0;
    for (;;)
    {
        pending = 0;
        // The instruction hook bounds each callback. A nonzero Unicorn
        // timeout also starts and joins a timer thread on every host transfer.
        checked(uc_emu_start(cpu.get(), next, returnAddress, 0, 0));
        if (instructions >= maximumInstructions)
            throw std::runtime_error("Original callback instruction limit exceeded");
        checked(uc_reg_read(cpu.get(), UC_X86_REG_EIP, &next));
        if (next == returnAddress)
        {
            uint32_t value;
            checked(uc_reg_read(cpu.get(), UC_X86_REG_EAX, &value));
            return value;
        }
        if (!pending || pending != next || ++engineCalls > maximumEngineCalls)
            throw std::runtime_error("Original callback did not return");

        checked(uc_reg_read(cpu.get(), UC_X86_REG_ESP, &stack));
        if (stack < stackLow || stack >= stackLow + stackFrameSize - 24)
            throw std::runtime_error("Invalid original callback stack");
        const uint32_t resume = readWord(stack);
        if (resume != returnAddress && !containsCode(resume))
            throw std::runtime_error("Invalid return from original engine call");

        const uint32_t result = dispatch(next, *this, stack + 4);
        if (resume == returnAddress)
            return result;
        stack += 4;
        checked(uc_reg_write(cpu.get(), UC_X86_REG_EAX, &result));
        checked(uc_reg_write(cpu.get(), UC_X86_REG_ESP, &stack));
        next = resume;
    }
}
