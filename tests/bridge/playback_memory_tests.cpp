// SPDX-License-Identifier: GPL-3.0-or-later
#define NOMINMAX
#include <windows.h>
#include "apps/mplayerc/bridge/PlaybackMemory.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

using namespace Bridge;
namespace fs = std::filesystem;
int checks = 0;
void Check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
    ++checks;
}
PlaybackMemoryRecord Record(const std::string& key, int64_t position = 123456) {
    PlaybackMemoryRecord r;
    r.key = key; r.source = key; r.session = MemoryTimestamp(); r.updated = r.session;
    r.positionMs = position; r.durationMs = 600000; r.rate = 1.5; r.hasSettings = true;
    return r;
}
int main(int argc, char** argv) {
    try {
        if (argc == 4) {
            PlaybackMemoryStore store;
            store.Save(MemoryWide(argv[1]), Record(argv[2], std::stoll(argv[3])), 200, true, true);
            return store.Flush() && !store.TakeError() ? 0 : 2;
        }
        Check(OnlineMemoryKey("https://www.youtube.com/watch?v=aBc_123&t=2") == "youtube:aBc_123", "YouTube ID case");
        Check(OnlineMemoryKey("https://youtu.be/aBc_123?si=test") == OnlineMemoryKey("https://m.youtube.com/shorts/aBc_123"), "YouTube aliases");
        Check(OnlineMemoryKey("https://youtu.be/ABC") != OnlineMemoryKey("https://youtu.be/abc"), "distinct ID case");
        Check(OnlineMemoryKey("https://www.bilibili.com/video/BVAbC/?p=01&share=foo") == "bilibili:BVAbC:p1", "Bilibili page normalization");
        Check(OnlineMemoryKey("https://bilibili.com/video/BVAbC?p=1", "123_p1") != OnlineMemoryKey("https://bilibili.com/video/BVAbC?p=2", "123_p1"), "Bilibili parts isolated");
        Check(OnlineMemoryKey("https://bilibili.com/bangumi/play/ss1").empty(), "season without resolved episode is unsafe");
        Check(MemorySource(L"https://www.bilibili.com/bangumi/play/ss123/?share=test") == MemorySource(L"https://m.bilibili.com/bangumi/play/ss123"), "season history source supports aliases without conflating episode identity");
        Check(OnlineMemoryKey("https://bilibili.com/bangumi/play/ep1") != OnlineMemoryKey("https://bilibili.com/bangumi/play/ep2"), "episodes isolated");
        Check(OnlineMemoryKey("https://youtube.com.evil/watch?v=abc").empty(), "exact host");
        Check(OnlineMemoryKey("https://youtube.com/watch#fragment?v=abc").empty(), "fragment cannot identify a video");
        Check(OnlineMemoryKey("https://bilibili.com/video/BVAbC#fragment?p=2") == "bilibili:BVAbC:p1", "fragment cannot change part");
        Check(!OnlineStartMs("https://youtu.be/abc#fragment?t=90"), "fragment query cannot override saved position");
        Check(OnlineStartMs("https://youtu.be/abc#t=90") == 90000, "explicit timestamp fragment still supported");
        Check(OnlineMemoryKey("https://youtu.be/aBc_123/?si=test") == "youtube:aBc_123"
            && OnlineMemoryKey("https://m.youtube.com/shorts/aBc_123/") == "youtube:aBc_123", "trailing slash on YouTube page");
        Check(OnlineStartMs("https://youtu.be/abc?t=1h2m3s") == 3723000, "compound explicit time");
        Check(OnlineStartMs("https://youtu.be/abc?t=0") == 0, "explicit zero");
        Check(!OnlineStartMs("https://youtu.be/abc?t=-1"), "negative time rejected");
        Check(!OnlineStartMs("https://youtu.be/abc?t=99999999999999999"), "time overflow rejected");
        Check(MemoryWide(MemoryUtf8(L"\x539f\x6587 a.srt")) == L"\x539f\x6587 a.srt", "Unicode round trip");
        wchar_t temp[MAX_PATH]; GetTempPathW(MAX_PATH, temp);
        auto folder = fs::path(temp) / (L"mpc-memory-test-" + std::to_wstring(MemoryTimestamp()));
        fs::create_directories(folder);
        const auto dir = folder.wstring() + L"\\";
        PlaybackMemoryStore store;
        Check(store.Read(dir, "A").status == MemoryReadStatus::Missing, "new store");
        auto a = Record("A"); a.dual.enabled = true; a.dual.layout = 1;
        a.dual.slots[0].path = L"C:\\subtitle\\\x539f\x6587 a.srt";
        a.dual.slots[0].delayMs = 500; a.dual.slots[1].embeddedTrack = 2;
        a.dual.slots[1].embeddedKey = L"SRT|English"; a.dual.slots[1].visible = false;
        a.dual.slots[1].bitmapScale = 125;
        store.Save(dir, a, 200, true, true); Check(store.Flush(), "save flushed");
        auto read = store.Read(dir, "A");
        Check(read.status == MemoryReadStatus::Found && read.record.positionMs == 123456, "position persisted with millisecond precision");
        Check(read.record.rate == 1.5 && read.record.dual.slots[0].path == a.dual.slots[0].path
            && read.record.dual.slots[1].embeddedKey == a.dual.slots[1].embeddedKey && !read.record.dual.slots[1].visible
            && read.record.dual.slots[1].bitmapScale == 125, "subtitle and speed round trip");
        auto older = a; older.positionMs = 5; older.session--; older.updated = MemoryTimestamp();
        store.Save(dir, older, 200, true, true); store.Flush();
        Check(store.Read(dir, "A").record.positionMs == 123456, "older session cannot overwrite newer session");
        a.positionMs = 2500; a.updated = MemoryTimestamp(); store.Save(dir, a, 200, true, false); store.Flush();
        Check(store.Read(dir, "A").record.positionMs == 2500 && store.Read(dir, "A").record.rate == 1.5, "position only preserves settings and supports rewind");
        a.rate = 2; a.positionMs = 9999; a.updated = MemoryTimestamp(); store.Save(dir, a, 200, false, true); store.Flush();
        Check(store.Read(dir, "A").record.positionMs == 2500 && store.Read(dir, "A").record.rate == 2, "settings only preserves position");
        // A reader may allow renaming but deny reading. A stale backup cannot
        // establish that it is safe to replace a primary in that state.
        auto busy = CreateFileW((folder / "playback-memory.json").c_str(), GENERIC_READ, FILE_SHARE_DELETE,
            nullptr, OPEN_EXISTING, 0, nullptr);
        Check(busy != INVALID_HANDLE_VALUE, "unreadable primary fixture");
        store.Save(dir, Record("while-busy"), 200, true, true);
        const bool flushed = store.Flush();
        const bool refused = store.TakeError();
        const auto unavailable = store.Read(dir, "A").status;
        CloseHandle(busy);
        Check(store.Read(dir, "A").record.rate == 2, "transient read failure must not roll back the primary");
        Check(unavailable == MemoryReadStatus::Unavailable && store.TakeError(), "unreadable primary must not serve stale backup");
        Check(flushed && refused, "unreadable primary blocks writes");
        Check(store.Read(dir, "while-busy").status == MemoryReadStatus::Missing, "failed write leaves no new record");
        store.Erase(dir, "A"); store.Flush(); store.Save(dir, a, 200, true, true); store.Flush();
        Check(store.Read(dir, "A").status == MemoryReadStatus::Deleted, "deletion rejects stale writes");
        { std::ofstream file(folder / "playback-memory.json", std::ios::binary); file << "broken after deletion"; }
        Check(store.Read(dir, "A").status == MemoryReadStatus::Deleted, "backup cannot resurrect a deleted record");
        {
            std::ofstream file(folder / "playback-memory.json", std::ios::binary);
            file << R"({"schemaVersion":1,"records":[]})" << '\0' << "torn tail";
        }
        Check(store.Read(dir, "A").status == MemoryReadStatus::Deleted,
            "a NUL-truncated primary must not mask the recovery snapshot");
        auto reopened = Record("A", 7000); store.Save(dir, reopened, 200, true, true); store.Flush();
        Check(store.Read(dir, "A").record.positionMs == 7000, "new session can record after deletion");
        store.Erase(dir); store.Flush(); store.Save(dir, reopened, 200, true, true); store.Flush();
        Check(store.Read(dir, "A").status == MemoryReadStatus::Deleted, "clear all rejects stale writes and migration");
        for (int i = 0; i < 12; ++i) store.Save(dir, Record(std::to_string(i), i * 1000), 10, true, true);
        store.Flush();
        Check(store.Read(dir, "0").status != MemoryReadStatus::Found && store.Read(dir, "11").status == MemoryReadStatus::Found, "capacity evicts oldest");
        // A corrupted primary must recover the last complete atomic backup.
        { std::ofstream file(folder / "playback-memory.json", std::ios::binary); file << "{truncated"; }
        Check(store.Read(dir, "10").status == MemoryReadStatus::Found, "backup recovery");
        store.Save(dir, Record("backup-recovered"), 200, true, true); store.Flush();
        Check(store.Read(dir, "backup-recovered").status == MemoryReadStatus::Found, "save after backup recovery");
        { std::ofstream file(folder / "playback-memory.json", std::ios::binary); file << "{\"schemaVersion\":99,\"records\":[]}"; }
        store.Save(dir, Record("future"), 200, true, true); store.Flush();
        Check(store.Read(dir, "future").status == MemoryReadStatus::Unavailable, "future schema is not overwritten");
        Check(store.TakeError(), "write failure surfaced");
        fs::remove(folder / "playback-memory.json"); fs::remove(folder / "playback-memory.json.bak");
        // Separate processes share one directory, each preserving the other's entries.
        wchar_t executable[32768]; GetModuleFileNameW(nullptr, executable, 32768);
        PROCESS_INFORMATION children[2]{};
        for (int i = 0; i < 2; ++i) {
            std::wstring command = L"\"" + std::wstring(executable) + L"\" \"" + folder.wstring() + L"\\\\\" child" + std::to_wstring(i) + L" 4567";
            STARTUPINFOW startup{}; startup.cb = sizeof(startup);
            Check(CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &children[i]) != FALSE, "child process launched");
        }
        for (auto& child : children) {
            Check(WaitForSingleObject(child.hProcess, 10000) == WAIT_OBJECT_0, "child process finished");
            DWORD code = 1; GetExitCodeProcess(child.hProcess, &code); Check(code == 0, "child save succeeded");
            CloseHandle(child.hProcess); CloseHandle(child.hThread);
        }
        Check(store.Read(dir, "child0").status == MemoryReadStatus::Found && store.Read(dir, "child1").status == MemoryReadStatus::Found, "cross-process merge");
        auto local = folder / L"\x89c6\x9891 file.mp4";
        { std::ofstream file(local); file << "content"; }
        const auto original = LocalMemoryKey(local.wstring());
        Check(!original.empty() && original == LocalMemoryKey((folder / L"." / local.filename()).wstring()), "normalized local path");
        { std::ofstream file(local); file << "replacement content"; }
        Check(original != LocalMemoryKey(local.wstring()), "same path replacement invalidates identity");
        auto destination = folder / "moved"; fs::create_directory(destination);
        const auto moved = destination.wstring() + L"\\";
        Check(store.Relocate(dir, moved), "settings-directory migration");
        Check(store.Read(moved, "child0").status == MemoryReadStatus::Found && !fs::exists(folder / "playback-memory.json"), "migration preserves records and retires old file");
        auto lock = CreateFileW((moved + L"playback-memory.lock").c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        Check(lock != INVALID_HANDLE_VALUE, "exclusive lock fixture");
        store.Save(moved, Record("locked"), 200, true, true);
        Check(store.Flush() && store.TakeError(), "bounded lock failure surfaces without hanging");
        CloseHandle(lock);
        Check(store.Read(moved, "locked").status == MemoryReadStatus::Missing, "lock failure does not create partial record");
        store.Erase(dir, "child0");
        Check(store.Relocate(dir, moved) && !store.TakeError(), "merge a deletion into an existing directory");
        Check(store.Read(moved, "child0").status == MemoryReadStatus::Deleted, "migration honors source deletions");
        { std::ofstream file(destination / "playback-memory.json", std::ios::binary); file << "{truncated"; }
        Check(store.Read(moved, "child0").status == MemoryReadStatus::Deleted
            && store.Read(moved, "child1").record.positionMs == 4567, "migration backup must not resurrect forgotten history");
        {
            std::ofstream file(folder / "playback-memory.json", std::ios::binary);
            file << R"({"schemaVersion":1,"records":[],"deleted":{)";
            for (int i = 0; i < 4096; ++i) file << (i ? "," : "") << "\"gone" << i << "\":1";
            file << "}}";
        }
        Check(store.Relocate(dir, moved), "merge two histories at deletion limit");
        Check(store.Read(moved, "child1").record.positionMs == 4567
            && store.Read(moved, "gone0").status == MemoryReadStatus::Deleted, "merged history remains readable at deletion limit");
        Check(store.Relocate(moved, dir) && store.Read(dir, "child1").record.positionMs == 4567,
            "moving compacted history back preserves surviving records");
        auto survivor = store.Read(dir, "child1").record;
        survivor.positionMs = 999; survivor.updated = MemoryTimestamp();
        store.Save(dir, survivor, 200, true, true);
        Check(store.Read(dir, "child1").record.positionMs == 999, "live session can still save after deletion compaction");
        survivor.key = survivor.source = "child0";
        store.Save(dir, survivor, 200, true, true);
        Check(store.Read(dir, "child0").status == MemoryReadStatus::Deleted, "compaction still blocks stale writes to deleted records");
        // Hold the worker at a preceding trim until both partial saves are queued.
        auto pending = Record("queued", 3141);
        auto settingsOnly = pending;
        settingsOnly.rate = 2.5; settingsOnly.positionMs = 0; settingsOnly.updated = MemoryTimestamp();
        lock = CreateFileW((moved + L"playback-memory.lock").c_str(), GENERIC_READ | GENERIC_WRITE, 0,
            nullptr, OPEN_EXISTING, 0, nullptr);
        Check(lock != INVALID_HANDLE_VALUE, "queued save barrier");
        store.Trim(moved, 200);
        store.Save(dir, pending, 200, true, false);
        store.Save(dir, settingsOnly, 200, false, true);
        CloseHandle(lock);
        Check(store.Flush() && !store.TakeError(), "queued saves drained");
        const auto queued = store.Read(dir, pending.key);
        Check(queued.record.hasPosition && queued.record.positionMs == 3141
            && queued.record.hasSettings && queued.record.rate == 2.5, "queued settings save cannot erase pending position");
        auto lateClose = Record("shared", 1000);
        auto owner = Record("shared", 2000);
        lateClose.updated = MemoryTimestamp();
        store.Save(dir, owner, 200, true, true);
        store.Save(moved, lateClose, 200, true, true);
        Check(store.Relocate(moved, dir) && !store.TakeError(), "merge histories from overlapping sessions");
        Check(store.Read(dir, owner.key).record.positionMs == 2000, "migration prioritizes session ownership over close time");
        owner.positionMs = 3000; owner.updated = MemoryTimestamp();
        store.Save(moved, owner, 200, true, true);
        Check(store.Relocate(moved, dir) && store.Read(dir, owner.key).record.positionMs == 3000,
            "within a session migration selects the latest update");
        const std::string limit(8192, 'x');
        store.Erase(dir, limit);
        Check(store.Flush() && !store.TakeError() && store.Read(dir, limit).status == MemoryReadStatus::Deleted,
            "maximum deletion source round trips");
        store.Erase(dir, limit + "x");
        Check(store.Read(dir, owner.key).record.positionMs == 3000,
            "oversized deletion must not invalidate both copies of the history");
        Check(store.TakeError(), "oversized deletion is reported");
        auto invalid = owner;
        invalid.subtitlePath = limit + "x";
        invalid.positionMs = 1;
        store.Save(dir, invalid, 200, true, true);
        Check(store.Read(dir, owner.key).record.positionMs == 3000 && store.TakeError(),
            "unreadable fields cannot replace a valid record");
        invalid = owner;
        invalid.rate = 20;
        store.Save(dir, invalid, 200, true, true);
        Check(store.Read(dir, owner.key).record.positionMs == 3000 && store.TakeError(),
            "invalid numeric settings cannot discard a record");
        // A smaller history limit is also a deletion. It must survive losing
        // the primary, just like an explicit "forget" or directory migration.
        const auto trimFolder = folder / "trim";
        fs::create_directory(trimFolder);
        const auto trimDir = trimFolder.wstring() + L"\\";
        for (int i = 0; i < 11; ++i) store.Save(trimDir, Record(std::to_string(i), i), 20, true, true);
        store.Trim(trimDir, 10);
        Check(store.Flush() && !store.TakeError(), "history limit applied");
        { std::ofstream file(trimFolder / "playback-memory.json"); file << "broken"; }
        Check(store.Read(trimDir, "0").status == MemoryReadStatus::Deleted &&
            store.Read(trimDir, "10").record.positionMs == 10, "backup must respect the reduced history limit");
        store.Save(trimDir, Record("11", 11), 10, true, true);
        Check(store.Flush() && !store.TakeError(), "eviction after recovery");
        fs::remove(trimFolder / "playback-memory.json");
        Check(store.Read(trimDir, "1").status == MemoryReadStatus::Deleted &&
            store.Read(trimDir, "11").record.positionMs == 11, "automatic eviction survives primary loss");
        store.Save(trimDir, Record("recent", 42), 20, true, true);
        Check(store.Flush() && !store.TakeError(), "recovered before migration");
        const auto backup = trimFolder / "playback-memory.json.bak";
        auto held = CreateFileW(backup.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        Check(held != INVALID_HANDLE_VALUE, "source backup held against deletion");
        bool relocated = store.Relocate(trimDir, moved);
        CloseHandle(held);
        Check(!relocated && store.Read(trimDir, "recent").record.positionMs == 42,
            "failed source retirement must not expose a stale backup as the current history");
        Check(store.Relocate(trimDir, moved) && !fs::exists(backup)
            && store.Read(moved, "recent").record.positionMs == 42, "migration retry is safe");
        const auto target = destination / "playback-memory.json";
        const auto targetBackup = destination / "playback-memory.json.bak";
        held = CreateFileW(targetBackup.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
            nullptr, OPEN_EXISTING, 0, nullptr);
        Check(held != INVALID_HANDLE_VALUE, "destination backup held against replacement");
        store.Erase(moved, "recent");
        const bool rejected = store.Flush() && store.TakeError();
        CloseHandle(held);
        Check(rejected && store.Read(moved, "recent").record.positionMs == 42,
            "a blocked recovery file must not leave a half-committed deletion");
        store.Erase(moved, "recent");
        Check(store.Flush() && !store.TakeError(), "delete retry");
        fs::remove(target);
        Check(store.Read(moved, "recent").status == MemoryReadStatus::Deleted,
            "committed deletion survives primary loss");
        Check(!fs::exists(target.wstring() + L".tmp") && !fs::exists(targetBackup.wstring() + L".tmp"),
            "staging files cleaned up");
        Check(fs::canonical(folder).parent_path() == fs::canonical(fs::path(temp))
            && folder.filename().wstring().find(L"mpc-memory-test-") == 0, "cleanup stays in the owned temporary directory");
        fs::remove_all(folder);
        std::cout << checks << " playback memory checks passed\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << "FAIL: " << error.what() << '\n'; return 1; }
}
