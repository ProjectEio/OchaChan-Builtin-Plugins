#pragma once

#include <FEXCore/Core/HostFeatures.h>
#include <FEXCore/Utils/CompilerDefs.h>
#include <charconv>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <sys/auxv.h>
#include <unistd.h>
#ifdef __aarch64__
#include <asm/hwcap.h>
#endif

namespace fusion64 {

// Detect real ARM64 host capabilities and apply the upstream FEX errata
// workarounds (Qualcomm Oryon RNDRRS hang, Cortex LDAPUR erratum 3877900).
inline FEXCore::HostFeatures detectHostFeatures() {
    FEXCore::HostFeatures features{};
    features.DCacheLineLog2 = 4; // 64-byte default
    features.ProcessPID = static_cast<uint32_t>(getpid());
    features.ProcessFeatures.HostType = FEXCore::HostFeatures::HostTypeEnum::Linux;
    features.ProcessFeatures.Is64BitMode = 1;
    features.ProcessFeatures.SupportsAVX = 1;
    features.Supports3DNow = 1;
    features.SupportsCacheMaintenanceOps = 1;
#if FEX_HAS_PRESERVE_ALL_ATTR
    features.SupportsPreserveAllABI = 1;
#endif

    long cores = sysconf(_SC_NPROCESSORS_ONLN);
    if (cores < 1) cores = 1;
    if (cores > 32) cores = 32;
    features.CPUMIDRs.resize(static_cast<size_t>(cores), 0);

#if defined(__aarch64__)
    const unsigned long hwcap = getauxval(AT_HWCAP);
    const unsigned long hwcap2 = getauxval(AT_HWCAP2);

    uint64_t ctr = 0;
    uint64_t midr = 0;
    uint64_t dczid = 0b10000;
    __asm__ volatile("mrs %0, ctr_el0" : "=r"(ctr));
    __asm__ volatile("mrs %0, dczid_el0" : "=r"(dczid));
    if (ctr) {
        features.DCacheLineLog2 = (ctr >> 16) & 0xFU;
    }
    if ((dczid & 0b10000) == 0) {
        const uint64_t blockSize = (1ULL << (dczid & 0b1111)) * sizeof(uint32_t);
        features.SupportsCLZERO = (blockSize == 64);
    }

    auto field = [](uint64_t reg, unsigned shift) -> uint32_t {
        return static_cast<uint32_t>((reg >> shift) & 0xFULL);
    };

#ifdef HWCAP_CPUID
    const bool hasCpuid = (hwcap & HWCAP_CPUID) != 0;
#else
    const bool hasCpuid = (hwcap & (1UL << 11)) != 0;
#endif

    if (hasCpuid) {
        uint64_t isar0 = 0, isar1 = 0, isar2 = 0;
        uint64_t mmfr0 = 0, mmfr1 = 0;
        __asm__ volatile("mrs %0, ID_AA64ISAR0_EL1" : "=r"(isar0));
        __asm__ volatile("mrs %0, ID_AA64ISAR1_EL1" : "=r"(isar1));
        __asm__ volatile("mrs %0, ID_AA64ISAR2_EL1" : "=r"(isar2));
        __asm__ volatile("mrs %0, ID_AA64MMFR0_EL1" : "=r"(mmfr0));
        __asm__ volatile("mrs %0, ID_AA64MMFR1_EL1" : "=r"(mmfr1));
        __asm__ volatile("mrs %0, MIDR_EL1" : "=r"(midr));

        features.SupportsAES = field(isar0, 4) >= 1;
        features.SupportsPMULL_128Bit = field(isar0, 4) >= 2;
        features.SupportsSHA = field(isar0, 8) >= 1 && field(isar0, 12) >= 1;
        features.SupportsCRC = field(isar0, 16) >= 1;
        features.SupportsAtomics = field(isar0, 20) >= 2;
        features.SupportsDotProd = field(isar0, 44) >= 1;
        features.SupportsFlagM = field(isar0, 52) >= 1;
        features.SupportsFlagM2 = field(isar0, 52) >= 2;
        features.SupportsRAND = field(isar0, 60) >= 1;

        features.SupportsFCMA = field(isar1, 16) >= 1;
        features.SupportsRCPC = field(isar1, 20) >= 1;
        features.SupportsTSOImm9 = field(isar1, 20) >= 2;
        features.SupportsFRINTTS = field(isar1, 32) >= 1;
        features.SupportsBF16 = field(isar1, 44) >= 1;
        features.SupportsI8MM = field(isar1, 52) >= 1;

        features.SupportsWFXT = field(isar2, 0) >= 2;
        features.SupportsRPRES = field(isar2, 4) >= 1;
        features.SupportsMOPS = field(isar2, 16) >= 1;
        features.SupportsCSSC = field(isar2, 52) >= 1;

        features.SupportsECV = field(mmfr0, 60) >= 2;
        features.SupportsAFP = field(mmfr1, 44) >= 1;
    } else {
        // Fallback strictly to AT_HWCAP / AT_HWCAP2 when CPUID MRS is absent.
        features.SupportsAES = (hwcap & (1UL << 3)) != 0;
        features.SupportsPMULL_128Bit = (hwcap & (1UL << 4)) != 0;
        features.SupportsSHA = ((hwcap & (1UL << 5)) != 0) && ((hwcap & (1UL << 6)) != 0);
        features.SupportsCRC = (hwcap & (1UL << 7)) != 0;
        features.SupportsAtomics = (hwcap & (1UL << 8)) != 0;
        features.SupportsFCMA = (hwcap & (1UL << 14)) != 0;
        features.SupportsRCPC = (hwcap & (1UL << 15)) != 0;
        features.SupportsDotProd = (hwcap & (1UL << 20)) != 0;
        features.SupportsFlagM = (hwcap & (1UL << 27)) != 0;

        features.SupportsTSOImm9 = (hwcap2 & (1UL << 1)) != 0;
        features.SupportsFRINTTS = (hwcap2 & (1UL << 4)) != 0;
        features.SupportsFlagM2 = (hwcap2 & (1UL << 7)) != 0;
        features.SupportsI8MM = (hwcap2 & (1UL << 13)) != 0;
        features.SupportsBF16 = (hwcap2 & (1UL << 14)) != 0;
        features.SupportsRAND = (hwcap2 & (1UL << 16)) != 0;
        features.SupportsECV = (hwcap2 & (1UL << 19)) != 0;
        features.SupportsAFP = (hwcap2 & (1UL << 20)) != 0;
        features.SupportsRPRES = (hwcap2 & (1UL << 21)) != 0;
    }

    features.SupportsAES256 = features.SupportsAVX() && features.SupportsAES;

    // Populate per-core MIDR values; fall back to current core's MIDR if sysfs is denied.
    for (long i = 0; i < cores; ++i) {
        uint32_t coreMidr = static_cast<uint32_t>(midr);
        char path[96];
        snprintf(path, sizeof(path), "/sys/devices/system/cpu/cpu%ld/regs/identification/midr_el1", i);
        if (FILE *fp = fopen(path, "r")) {
            char buf[32]{};
            if (fgets(buf, sizeof(buf), fp) && buf[0] == '0' && (buf[1] == 'x' || buf[1] == 'X')) {
                uint64_t parsed = 0;
                const char *start = buf + 2;
                const char *end = start + strlen(start);
                auto res = std::from_chars(start, end, parsed, 16);
                if (res.ec == std::errc()) {
                    coreMidr = static_cast<uint32_t>(parsed);
                }
            }
            fclose(fp);
        }
        features.CPUMIDRs[static_cast<size_t>(i)] = coreMidr;
    }

    // Float exception trapping test matching FEX upstream HostFeatures.cpp.
    constexpr uint64_t exceptionEnableTraps =
        (1ULL << 8) | (1ULL << 9) | (1ULL << 10) | (1ULL << 11) | (1ULL << 12) | (1ULL << 15);
    uint64_t origFpcr = 0;
    __asm__ volatile("mrs %0, fpcr" : "=r"(origFpcr));
    __asm__ volatile("msr fpcr, %0" :: "r"(origFpcr | exceptionEnableTraps));
    uint64_t testFpcr = 0;
    __asm__ volatile("mrs %0, fpcr" : "=r"(testFpcr));
    __asm__ volatile("msr fpcr, %0" :: "r"(origFpcr));
    features.SupportsFloatExceptions = (testFpcr & exceptionEnableTraps) == exceptionEnableTraps;

    auto impl = [](uint32_t m) -> uint32_t { return (m >> 24) & 0xFFU; };
    auto part = [](uint32_t m) -> uint32_t { return (m >> 4) & 0xFFFU; };

    // Errata from FEX Source/Common/HostFeatures.cpp:
    // 1. Qualcomm Oryon: RNDRRS never succeeds -> disable hardware RNG.
    // 2. ARM Cortex erratum 3877900: LDAPUR has full Load-Acquire ordering -> disable LRCPC2.
    for (uint32_t m : features.CPUMIDRs) {
        const uint32_t i = impl(m);
        const uint32_t p = part(m);
        if (i == 0x51 && (p == 0x001 || p == 0x002)) {
            features.SupportsRAND = 0;
        }
        if (i == 0x41 && (p == 0xd4e || p == 0xd4f || p == 0xd82 || p == 0xd83 ||
                          p == 0xd84 || p == 0xd85 || p == 0xd8c || p == 0xd90)) {
            features.SupportsTSOImm9 = 0;
        }
    }
#else
    features.CPUMIDRs[0] = 0;
#endif
    return features;
}

} // namespace fusion64
