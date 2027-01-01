// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "MatroskaSubtitleSource.h"
#include <array>
#include <thread>
#include <functional>

namespace Bridge {
struct SubtitleFileRequest { std::wstring key, nativeName; std::string codec; };
struct PreparedFileSubtitle {
    uint64_t uid = 0;
    std::shared_ptr<CSimpleTextSubtitle> text;
    CComPtr<ISubStream> picture;
};
enum class SubtitlePreparationPhase { Queued, Catalog, Packets, Decoding, Complete };
class SubtitleFilePreparation final {
public:
    using Reader = std::function<MatroskaSubtitleReadResult(const std::wstring&, const std::vector<uint64_t>&,
        const std::atomic<bool>&, uint64_t, std::atomic<int64_t>*)>;
private:
    struct State;
    std::shared_ptr<State> state;
public:
    // Valid only after Ready(), except atomic progress. Worker state outlives
    // this UI handle when cancellation is waiting on storage I/O.
    std::atomic<int64_t>& scannedTime;
    SubtitleReadStatus& status;
    std::array<PreparedFileSubtitle,2>& result;
    SubtitleFilePreparation(std::wstring path, const std::array<SubtitleFileRequest,2>& requests, Reader reader = ReadMatroskaSubtitles);
    ~SubtitleFilePreparation();
    SubtitleFilePreparation(const SubtitleFilePreparation&) = delete;
    SubtitleFilePreparation& operator=(const SubtitleFilePreparation&) = delete;
    // Discard a mismatched handle, even for an external-only selection.
    // Return true only when a new read starts. Style edits reuse the result.
    static bool Update(std::unique_ptr<SubtitleFilePreparation>& current, const std::wstring& file,
        const std::array<SubtitleFileRequest,2>& selected);
    bool Matches(const std::wstring& file, const std::array<SubtitleFileRequest,2>& selected) const;
    bool Ready() const;
    SubtitlePreparationPhase Phase() const;
    // Process shutdown/tests only. UI cancellation never drains the executor.
    static bool Drain(unsigned milliseconds);
};
}
