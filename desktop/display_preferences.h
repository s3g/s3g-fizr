#pragma once

#include <cstdlib>
#include <filesystem>
#include <fstream>

namespace desktop {
// Both plug-in formats use the same user preference. A missing marker is the
// default (show hints), so disabling hints needs no read/modify/write transaction.
inline std::filesystem::path hiddenHintsMarker() {
    std::filesystem::path directory;
    if (const char *overrideDir = std::getenv("S3G_FIZR_PREFERENCES_DIR"))
        directory = std::filesystem::u8path(overrideDir); // Also isolates the host test.
#ifdef _WIN32
    else if (const wchar_t *local = _wgetenv(L"LOCALAPPDATA"))
        directory = std::filesystem::path(local) / L"s3g" / L"FIZR";
#else
    else if (const char *home = std::getenv("HOME"))
        directory = std::filesystem::path(home) / "Library" / "Application Support" / "s3g" / "FIZR";
#endif
    return directory.is_absolute() ? directory / "hide-helper-text" : std::filesystem::path{};
}

inline bool showHelperText() {
    std::error_code error;
    auto marker = hiddenHintsMarker();
    return marker.empty() || !std::filesystem::exists(marker, error);
}

inline bool saveHelperText(bool show) {
    const auto marker = hiddenHintsMarker();
    if (marker.empty())
        return false;
    std::error_code error;
    if (show) {
        std::filesystem::remove(marker, error);
        return !error;
    }
    std::filesystem::create_directories(marker.parent_path(), error);
    return !error && std::ofstream(marker, std::ios::app).good();
}
} // namespace desktop
