// CyOrbe.CySkalyrLink: CyOrbe is built against the CySkalyr (and CySokl) it links, and its
// translation units keep the floating-point rules that make CySkalyr's results reproducible.
#include "cyorbe/CyOrbe.h"

#include <cyskalyr/CySkalyr.h>
#include <cysokl/platform/Cpu.h>
#include <cysokl/types/Version.h>

#include <cstdio>
#include <cstdlib>

namespace {

int gFailures = 0;

void checkImpl(bool cond, const char* expr, const char* file, int line) {
    if (!cond) {
        std::fprintf(stderr, "[FAIL] %s:%d: %s\n", file, line, expr);
        ++gFailures;
    }
}

#define CHECK(expr) checkImpl(static_cast<bool>(expr), #expr, __FILE__, __LINE__)

void printVersion(const char* what, const cysokl::Version& v) {
    std::printf("  %-34s %u.%u.%u\n", what, static_cast<unsigned>(v.major), static_cast<unsigned>(v.minor),
                static_cast<unsigned>(v.patch));
}

void testLinkedVersions() {
    printVersion("CySkalyr headers", cyskalyr::kCySkalyrVersion);
    printVersion("CySkalyr linked library", cyskalyr::linkedVersion());
    printVersion("CySkalyr built against CySokl", cyskalyr::builtAgainstCySoklVersion());
    printVersion("CySokl headers", cysokl::kCySoklVersion);
    printVersion("CySokl linked library", cysokl::linkedVersion());

    // Headers and library of the same CySkalyr, and of the same CySokl (one copy per process).
    CHECK(cyskalyr::linkedVersion() == cyskalyr::kCySkalyrVersion);
    CHECK(cysokl::linkedVersion() == cysokl::kCySoklVersion);
    CHECK(cyskalyr::builtAgainstCySoklVersion() == cysokl::linkedVersion());
    // At least the version CyOrbe is validated against, as find_package(CySkalyr 0.11.1) and
    // find_dependency(CySokl 0.3.1) require. A later 0.x minor may change results:
    // CyOrbe.FormatBytesRegression and the fingerprints catch it.
    CHECK(cyskalyr::kCySkalyrVersion.major == 0 &&
          (cyskalyr::kCySkalyrVersion.minor > 11 ||
           (cyskalyr::kCySkalyrVersion.minor == 11 && cyskalyr::kCySkalyrVersion.patch >= 1)));
    CHECK(cysokl::kCySoklVersion.major == 0 &&
          (cysokl::kCySoklVersion.minor > 3 || (cysokl::kCySoklVersion.minor == 3 && cysokl::kCySoklVersion.patch >= 1)));
}

void testFloatEnvironment() {
    // This translation unit (CyOrbe's flags) and the compiled CySkalyr: no contraction, no fast-math.
    std::printf("  floatEnvironmentIsStrict()          %d\n", cyskalyr::floatEnvironmentIsStrict() ? 1 : 0);
    std::printf("  libraryFloatEnvironmentIsStrict()   %d\n", cyskalyr::libraryFloatEnvironmentIsStrict() ? 1 : 0);
    CHECK(cyskalyr::floatEnvironmentIsStrict());
    CHECK(cyskalyr::libraryFloatEnvironmentIsStrict());
}

void testKernelDispatch() {
    std::printf("  CPU                                 %s\n", cysokl::cpuInfo().brand);
    std::printf("  kernel tier / fused available       %s / %d\n", cysokl::toString(cyskalyr::activeKernelBackend()),
                cyskalyr::fusedKernelsAvailable() ? 1 : 0);
}

} // namespace

int main() {
    testLinkedVersions();
    testFloatEnvironment();
    testKernelDispatch();

    if (gFailures != 0) {
        std::fprintf(stderr, "CyOrbe.CySkalyrLink FAILED with %d error(s).\n", gFailures);
        return EXIT_FAILURE;
    }
    std::printf("CyOrbe.CySkalyrLink PASSED.\n");
    return EXIT_SUCCESS;
}
