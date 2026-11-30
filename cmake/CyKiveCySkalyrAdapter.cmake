# CyOrbe::CyKive and CyKive's CySkalyr adapter.
#
# CyOrbe's formats store cyskalyr::DVec3, DQuat and SectorCoord. No library may specialise
# cykive::TypeSchema for a cyskalyr:: type: the specialisations belong to one header shared by the
# whole Cyngine ecosystem, shipped by CyKive (its "CySkalyr adapter": CyKive built with the option
# CYKIVE_WITH_CYSKALYR exports the target CyKive::CySkalyr and the header
# cykive/reflect/CySkalyrAdapters.h). Until a CyKive package provides it, CyOrbe::CyKive is FROZEN:
# its sources stay in the repository and are not compiled.
#
# The freeze lifts by itself: when the CyKive package found defines CyKive::CySkalyr, a trial
# compilation checks that its schemas have the canonical form, CyOrbe includes the header (through
# the generated cyorbe/persistence/CyKiveCySkalyrAdapter.h) and links the target, and
# CyOrbe.FormatBytesRegression compares every format with the bytes recorded before the freeze
# (tests/data/format-v2).

set(CYORBE_CYKIVE_ADAPTER_TARGET CyKive::CySkalyr)
set(CYORBE_CYKIVE_ADAPTER_HEADER "cykive/reflect/CySkalyrAdapters.h")
set(CYORBE_CYKIVE_ADAPTER_EXPECTED
    "the target ${CYORBE_CYKIVE_ADAPTER_TARGET} (CyKive built with CYKIVE_WITH_CYSKALYR) and its header "
    "${CYORBE_CYKIVE_ADAPTER_HEADER}, with cykive::TypeSchema<cyskalyr::DVec3> \"CySkalyr.DVec3\" (1 x, 2 y, 3 z), "
    "cykive::TypeSchema<cyskalyr::DQuat> \"CySkalyr.DQuat\" (1 x, 2 y, 3 z, 4 w = 1.0 by default) and "
    "cykive::TypeSchema<cyskalyr::SectorCoord> \"CySkalyr.SectorCoord\" (1 x, 2 y, 3 z), all version 1")
string(JOIN "" CYORBE_CYKIVE_ADAPTER_EXPECTED ${CYORBE_CYKIVE_ADAPTER_EXPECTED})

# out_usable: TRUE when the adapter can be used. out_problem: why not, empty when it can.
function(cyorbe_find_cykive_cyskalyr_adapter out_usable out_problem)
    if(NOT TARGET ${CYORBE_CYKIVE_ADAPTER_TARGET})
        set(${out_usable} FALSE PARENT_SCOPE)
        set(${out_problem} "the CyKive package found (${CyKive_DIR}) has no ${CYORBE_CYKIVE_ADAPTER_TARGET} target" PARENT_SCOPE)
        return()
    endif()

    # The adapter must have the canonical form, or every CyOrbe format would silently change.
    set(_check_dir "${CMAKE_CURRENT_BINARY_DIR}/cyorbe_cykive_adapter_check")
    file(WRITE "${_check_dir}/check.cpp" "#include <cyskalyr/CySkalyr.h>
#include <cykive/CyKive.h>
#include <${CYORBE_CYKIVE_ADAPTER_HEADER}>
#include <string_view>
static_assert(cykive::TypeSchema<cyskalyr::DVec3>::kTypeName == std::string_view(\"CySkalyr.DVec3\") &&
              cykive::TypeSchema<cyskalyr::DVec3>::kVersion == 1, \"cyskalyr::DVec3: not CySkalyr.DVec3 version 1\");
static_assert(cykive::TypeSchema<cyskalyr::DQuat>::kTypeName == std::string_view(\"CySkalyr.DQuat\") &&
              cykive::TypeSchema<cyskalyr::DQuat>::kVersion == 1, \"cyskalyr::DQuat: not CySkalyr.DQuat version 1\");
static_assert(cykive::TypeSchema<cyskalyr::SectorCoord>::kTypeName == std::string_view(\"CySkalyr.SectorCoord\") &&
              cykive::TypeSchema<cyskalyr::SectorCoord>::kVersion == 1, \"cyskalyr::SectorCoord: not CySkalyr.SectorCoord version 1\");
int main() { return 0; }
")
    try_compile(_canonical "${_check_dir}/build"
        SOURCES "${_check_dir}/check.cpp"
        LINK_LIBRARIES ${CYORBE_CYKIVE_ADAPTER_TARGET} CyKive::CyKive CySkalyr::CySkalyr
        CXX_STANDARD 20
        CXX_STANDARD_REQUIRED ON
        OUTPUT_VARIABLE _log)
    if(NOT _canonical)
        set(${out_usable} FALSE PARENT_SCOPE)
        string(REGEX MATCH "(error|static_assert)[^\n]*" _first_error "${_log}")
        set(${out_problem} "${CYORBE_CYKIVE_ADAPTER_TARGET} (${CYORBE_CYKIVE_ADAPTER_HEADER}) does not compile in the canonical form: ${_first_error}" PARENT_SCOPE)
        return()
    endif()

    set(${out_usable} TRUE PARENT_SCOPE)
    set(${out_problem} "" PARENT_SCOPE)
endfunction()
