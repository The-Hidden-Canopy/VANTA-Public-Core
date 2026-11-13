// Portions derived from The Hidden Canopy LLC, VANTA_Engine.
// Source: https://github.com/The-Hidden-Canopy/VANTA_Engine
// Public-core copy licensed under Apache-2.0; see LICENSE. Original attribution retained.
    const BwfMetadata metadata{.description = "VANTA native stem",
                               .originator = "Hidden Canopy",
                               .originator_reference = "native-001",
                               .origination_date = "2026-10-13",
                               .origination_time = "12:34:56",
                               .time_reference = 96'000U};
    const BwfExportResult bwf = export_bwf(wav, metadata);
    require(bwf.accepted() && bwf.wav_bytes.size() == wav.size() + 610U,
            "native BWF export must add one bounded bext chunk");
    std::string diagnostic;
    const auto round_trip = read_bwf_metadata(bwf.wav_bytes, &diagnostic);
    require(round_trip.has_value() && *round_trip == metadata && diagnostic.empty(),
            "native BWF metadata must round trip exactly");
    require(export_bwf(bwf.wav_bytes, metadata).status == BwfStatus::invalid_wave,
            "duplicate BWF metadata chunks must fail closed");
    BwfMetadata invalid_metadata = metadata;
    invalid_metadata.origination_date = "tomorrow";
    require(export_bwf(wav, invalid_metadata).status == BwfStatus::invalid_metadata,
            "invalid BWF date fields must fail closed");
    invalid_metadata = metadata;
    invalid_metadata.originator = std::string("native\0owner", 12U);
    require(export_bwf(wav, invalid_metadata).status == BwfStatus::invalid_metadata,
            "embedded NULs in BWF fixed fields must fail closed");
