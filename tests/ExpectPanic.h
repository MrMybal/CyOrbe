// Tests of what must stop the program (CY_PANIC): one process each, that succeeds when the panic comes
// with the expected message.
#pragma once

#include <cysokl/diag/Assert.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace cyorbe_test {

inline const char* gExpectedPanic = "";

inline cysokl::AssertAction onPanic(const cysokl::AssertInfo& info, void*) {
    const bool expected = info.kind == cysokl::AssertKind::Panic && std::strstr(info.message, gExpectedPanic) != nullptr;
    std::printf("%s: %s\n", expected ? "expected panic" : "ANOTHER FAILURE", info.message);
    std::fflush(stdout);
    std::_Exit(expected ? EXIT_SUCCESS : EXIT_FAILURE);
}

/// Returns only when nothing panicked: a failure.
inline int expectPanic(void (*run)(), const char* text) {
    gExpectedPanic = text;
    cysokl::setAssertHandler(onPanic);
    run();
    std::fprintf(stderr, "no panic with \"%s\"\n", text);
    return EXIT_FAILURE;
}

} // namespace cyorbe_test
