// NOT COMPILED. Kept while CyOrbe::CyKive is frozen; DELETE when the freeze is lifted.
//
// CyOrbe's own cykive::TypeSchema specialisations of the CySkalyr types, in the canonical form of the
// Cyngine ecosystem. They are no longer included anywhere: a library must not specialise a schema of
// a cyskalyr:: type (the shared adapter of CyKive will). They are the exact schemas with which the
// reference bytes of tests/data/format-v2 were recorded on 2026-11-30, before the freeze, so that the
// adapter can be compared with them (CyOrbe.FormatBytesRegression).
#pragma once
#error "CySkalyrSchemas.frozen.h is a reference, not a header: use CyKive's CySkalyr adapter"

namespace cykive {

template <>
struct TypeSchema<cyskalyr::DVec3> {
    static constexpr std::string_view kTypeName = "CySkalyr.DVec3";
    static constexpr SchemaVersion kVersion = 1;

    static void describe(auto& s) {
        s.template field<1>("x", &cyskalyr::DVec3::x);
        s.template field<2>("y", &cyskalyr::DVec3::y);
        s.template field<3>("z", &cyskalyr::DVec3::z);
    }
};

template <>
struct TypeSchema<cyskalyr::DQuat> {
    static constexpr std::string_view kTypeName = "CySkalyr.DQuat";
    static constexpr SchemaVersion kVersion = 1;

    static void describe(auto& s) {
        s.template field<1>("x", &cyskalyr::DQuat::x);
        s.template field<2>("y", &cyskalyr::DQuat::y);
        s.template field<3>("z", &cyskalyr::DQuat::z);
        s.template field<4>("w", &cyskalyr::DQuat::w).defaultValue(1.0);
    }
};

template <>
struct TypeSchema<cyskalyr::SectorCoord> {
    static constexpr std::string_view kTypeName = "CySkalyr.SectorCoord";
    static constexpr SchemaVersion kVersion = 1;

    static void describe(auto& s) {
        s.template field<1>("x", &cyskalyr::SectorCoord::x);
        s.template field<2>("y", &cyskalyr::SectorCoord::y);
        s.template field<3>("z", &cyskalyr::SectorCoord::z);
    }
};

} // namespace cykive
