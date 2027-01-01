// SPDX-License-Identifier: GPL-3.0-or-later
#include "Subtitles/stdafx.h"
#include "apps/mplayerc/bridge/MatroskaSubtitleReader.h"
#include "apps/mplayerc/bridge/MatroskaSubtitleSource.h"
#include "apps/mplayerc/bridge/SubtitleTextSource.h"
#include "apps/mplayerc/bridge/SubtitleFilePreparation.h"
#include <iostream>
#include <psapi.h>
#pragma comment(lib,"psapi.lib")

namespace {
bool WaitReady(Bridge::SubtitleFilePreparation& job) {
    const auto deadline = GetTickCount64()+5000;
    while (!job.Ready() && GetTickCount64()<deadline) Sleep(1);
    return job.Ready();
}
struct PipeGate {
    HANDLE read = nullptr, write = nullptr;
    std::atomic<bool> entered{false};
    std::atomic<DWORD> error{0};
    PipeGate() { if (!CreatePipe(&read,&write,nullptr,0)) throw std::runtime_error("pipe fixture"); }
    ~PipeGate() { CloseHandle(read); CloseHandle(write); }
};
int BlockedRead(bool exiting) {
    auto gate = std::make_shared<PipeGate>();
    Bridge::SubtitleFilePreparation::Reader reader = [gate](const auto&,const auto&,const auto&,auto,auto*) {
        BYTE data; DWORD count;
        gate->entered = true;
        if (!ReadFile(gate->read,&data,1,&count,nullptr)) gate->error = GetLastError();
        return Bridge::MatroskaSubtitleReadResult{};
    };
    auto job = std::make_unique<Bridge::SubtitleFilePreparation>(L"blocked",std::array<Bridge::SubtitleFileRequest,2>{},reader);
    const auto deadline = GetTickCount64()+5000;
    while (!gate->entered && GetTickCount64()<deadline) Sleep(1);
    if (!gate->entered) return 40;
    const auto start = GetTickCount64(); job.reset();
    if (GetTickCount64()-start>200) return 41;
    if (exiting) return 0; // process teardown must cancel and join its owned worker
    if (!Bridge::SubtitleFilePreparation::Drain(2000) || gate->error!=ERROR_OPERATION_ABORTED) return 42;
    std::cout << "PASS: actual synchronous ReadFile cancelled and worker drained, ms=" << GetTickCount64()-start << std::endl;
    return 0;
}
int LifecycleChecks(const std::wstring& folder) {
    if (const int error = BlockedRead(false)) return error;
    std::array<Bridge::SubtitleFileRequest,2> requests;
    requests[0] = {L"primary",L"English, Source 2 [Default]","S_TEXT/UTF8"};
    requests[1] = {L"secondary",L"Chinese, Source 3 [Default]","S_TEXT/UTF8"};
    {
        auto gate = std::make_shared<PipeGate>();
        auto blocked = std::make_unique<Bridge::SubtitleFilePreparation>(L"blocked",requests,
            [gate](const auto&,const auto&,const auto&,auto,auto*) {
                BYTE data; DWORD count; gate->entered=true;
                ReadFile(gate->read,&data,1,&count,nullptr);
                return Bridge::MatroskaSubtitleReadResult{};
            });
        const auto end = GetTickCount64()+5000;
        while (!gate->entered && GetTickCount64()<end) Sleep(1);
        if (!gate->entered) return 58;
        std::atomic<int> staleReads{0};
        Bridge::SubtitleFilePreparation stale(L"stale",requests,
            [&](const auto&,const auto&,const auto&,auto,auto*) { ++staleReads; return Bridge::MatroskaSubtitleReadResult{}; });
        Bridge::SubtitleFilePreparation current(folder+L"/plain.mkv",requests);
        if (!stale.Ready() || stale.status!=Bridge::SubtitleReadStatus::Cancelled || staleReads) return 59;
        blocked.reset();
        if (!WaitReady(current) || current.status!=Bridge::SubtitleReadStatus::Ready || !current.result[1].text) return 60;
        std::cout << "PASS: superseded queued work never reads or publishes into latest request" << std::endl;
    }
    {
        const auto file = folder + L"/plain.mkv";
        std::unique_ptr<Bridge::SubtitleFilePreparation> current;
        if (!Bridge::SubtitleFilePreparation::Update(current, file, requests) || !current
            || !WaitReady(*current) || !current->result[1].text) return 61;
        const auto text = current->result[1].text;
        if (Bridge::SubtitleFilePreparation::Update(current, file, requests) || !current
            || !current->Ready() || current->result[1].text != text) return 62;

        // Last embedded lane replaced via the normal subtitle menu between
        // completion and the UI poll. No MKV cue may replace the external file.
        auto mixed = requests;
        mixed[1] = {};
        if (!Bridge::SubtitleFilePreparation::Update(current, file, mixed) || !current
            || !WaitReady(*current) || current->status != Bridge::SubtitleReadStatus::Ready
            || !current->result[0].text || current->result[0].text->GetStrW(0,false) != L"line 2") return 63;
        if (Bridge::SubtitleFilePreparation::Update(current, file, {})) return 64;
        if (current) {
            if (current->Ready() && current->status == Bridge::SubtitleReadStatus::Ready && current->result[0].uid) {
                std::wcerr << L"Stale MKV cue after external selection: "
                    << current->result[0].text->GetStrW(0,false).GetString() << std::endl;
            }
            return 65;
        }
        std::cout << "PASS: external-only selection retires the completed MKV result before publication" << std::endl;
    }
    // Cancel after catalog/packet reads have succeeded and decoding has begun.
    auto large = [folder](const auto& path,const auto& uids,const auto& flag,auto budget,auto* progress) {
        auto result = Bridge::ReadMatroskaSubtitles(path,uids,flag,budget,progress);
        if (!uids.empty() && result.status==Bridge::SubtitleReadStatus::Ready) {
            auto packet = result.tracks[0].packets[0];
            result.tracks[0].packets.assign(100000,packet);
        }
        return result;
    };
    auto decoding = std::make_unique<Bridge::SubtitleFilePreparation>(folder+L"/plain.mkv",requests,large);
    const auto deadline = GetTickCount64()+5000;
    while (decoding->Phase()!=Bridge::SubtitlePreparationPhase::Decoding && !decoding->Ready() && GetTickCount64()<deadline) Sleep(1);
    if (decoding->Phase()!=Bridge::SubtitlePreparationPhase::Decoding) return 43;
    decoding.reset();
    if (!Bridge::SubtitleFilePreparation::Drain(2000)) return 44;
    std::cout << "PASS: decoding cancellation discards unfinished results" << std::endl;
    // Warm allocator/thread state before measuring repeated replacement.
    for (int i=0;i<5;++i) { Bridge::SubtitleFilePreparation warm(folder+L"/plain.mkv",requests); if (!WaitReady(warm)) return 45; }
    if (!Bridge::SubtitleFilePreparation::Drain(2000)) return 46;
    PROCESS_MEMORY_COUNTERS before{}, after{}; DWORD handlesBefore=0, handlesAfter=0;
    if (!GetProcessMemoryInfo(GetCurrentProcess(),&before,sizeof(before)) || !GetProcessHandleCount(GetCurrentProcess(),&handlesBefore)) return 47;
    ULONGLONG worst = 0;
    for (int i=0;i<100;++i) {
        const auto start = GetTickCount64();
        { Bridge::SubtitleFilePreparation replaced(folder+(i%2 ? L"/plain.mkv" : L"/missing.mkv"),requests); }
        worst = std::max(worst,GetTickCount64()-start);
    }
    { Bridge::SubtitleFilePreparation latest(folder+L"/plain.mkv",requests);
        if (!WaitReady(latest) || latest.status!=Bridge::SubtitleReadStatus::Ready || !latest.result[1].text) return 48;
    }
    if (!Bridge::SubtitleFilePreparation::Drain(2000)) return 49;
    if (!GetProcessMemoryInfo(GetCurrentProcess(),&after,sizeof(after)) || !GetProcessHandleCount(GetCurrentProcess(),&handlesAfter)) return 50;
    const auto growth = after.WorkingSetSize>before.WorkingSetSize ? after.WorkingSetSize-before.WorkingSetSize : 0;
    std::cout << "replacement_count=100 worst_request_ms=" << worst << " working_set_before=" << before.WorkingSetSize
        << " working_set_after=" << after.WorkingSetSize << " handles_before=" << handlesBefore << " handles_after=" << handlesAfter << std::endl;
    if (worst>200 || growth>64ull*1024*1024 || handlesAfter>handlesBefore+4) return 51;
    // A published PGS provider must own its lock even after its job disappears.
    for (auto& request : requests) request.codec = "S_HDMV/PGS";
    CComPtr<ISubStream> retained;
    { Bridge::SubtitleFilePreparation picture(folder+L"/pgs.mkv",requests);
        if (!WaitReady(picture) || picture.status!=Bridge::SubtitleReadStatus::Ready) return 52;
        retained = picture.result[0].picture;
    }
    if (!Bridge::SubtitleFilePreparation::Drain(2000)) return 53;
    auto source = dynamic_cast<CRenderedHdmvSubtitle*>(retained.p);
    std::vector<uint32_t> pixels(640*360,0xff000000); RECT box{};
    SubPicDesc surface{}; surface.w=640; surface.h=360; surface.bpp=32; surface.pitch=640*4;
    surface.bits=reinterpret_cast<BYTE*>(pixels.data()); surface.vidrect=CRect(0,0,640,360);
    if (!source || source->Render(surface,30000000,25,box)!=S_OK || IsRectEmpty(&box)) return 54;
    wchar_t executable[32768]; if (!GetModuleFileNameW(nullptr,executable,_countof(executable))) return 55;
    std::wstring command = L"\""+std::wstring(executable)+L"\" --cancel-shutdown";
    STARTUPINFOW startup{}; startup.cb=sizeof(startup); PROCESS_INFORMATION process{};
    const auto start = GetTickCount64();
    if (!CreateProcessW(executable,command.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,nullptr,&startup,&process)) return 56;
    const auto wait = WaitForSingleObject(process.hProcess,10000); DWORD code=1;
    if (wait==WAIT_OBJECT_0) GetExitCodeProcess(process.hProcess,&code);
    else TerminateProcess(process.hProcess,99); // cleanup only; timeout still fails
    CloseHandle(process.hThread); CloseHandle(process.hProcess);
    std::cout << "shutdown_ms=" << GetTickCount64()-start << " exit_code=" << code << std::endl;
    if (wait!=WAIT_OBJECT_0 || code) return 57;
    std::cout << "PASS: replacements, latest source, owned PGS lifetime and blocked-I/O process shutdown" << std::endl;
    return 0;
}
}

int wmain(int argc, wchar_t** argv) {
    if (!AfxWinInit(GetModuleHandleW(nullptr), nullptr, GetCommandLineW(), 0) || argc < 2) return 2;
    if (std::wstring(argv[1])==L"--cancel-shutdown") return BlockedRead(true);
    std::atomic<bool> cancelled{false};
    const std::wstring folder = argv[1];
    if (const int error = LifecycleChecks(folder)) return error;
    {
        CCritSec lock;
        std::atomic<bool> entered{false}, finished{false};
        Bridge::SubtitleFilePreparation::Reader slow = [&](const auto&,const auto&,const auto&,auto,auto*) {
            entered = true; Sleep(500); finished = true;
            return Bridge::MatroskaSubtitleReadResult{};
        };
        auto job = std::make_unique<Bridge::SubtitleFilePreparation>(L"slow",std::array<Bridge::SubtitleFileRequest,2>{},slow);
        const auto deadline = GetTickCount64()+5000;
        while (!entered && GetTickCount64()<deadline) Sleep(1);
        if (!entered) return 30;
        const auto start = GetTickCount64(); job.reset();
        const auto elapsed = GetTickCount64()-start;
        // Keep captured state alive until the injected read returns.
        while (!finished && GetTickCount64()<deadline) Sleep(1);
        std::cout << "cancel_request_ms=" << elapsed << std::endl;
        if (elapsed>200 || !finished || !Bridge::SubtitleFilePreparation::Drain(2000)) return 31;
    }
    {
        CCritSec lock;
        std::array<Bridge::SubtitleFileRequest,2> requests;
        requests[0] = {L"primary",L"English, Source 2 [Default]","S_TEXT/UTF8"};
        requests[1] = {L"secondary",L"Chinese, Source 3 [Default]","S_TEXT/UTF8"};
        Bridge::SubtitleFilePreparation job(folder+L"/plain.mkv",requests);
        const auto deadline = GetTickCount64()+5000;
        while (!job.Ready() && GetTickCount64()<deadline) Sleep(5);
        if (!job.Ready() || job.status!=Bridge::SubtitleReadStatus::Ready || !job.result[0].text
            || job.result[0].uid!=102 || job.result[1].uid!=103 || job.result[1].text->GetCount()!=2) return 25;
        if (!job.Matches(folder+L"/plain.mkv",requests) || job.Matches(folder+L"/other.mkv",requests)) return 26;
        requests[0].key = L"different source";
        if (job.Matches(folder+L"/plain.mkv",requests)) return 27;
        requests[0].nativeName = L"Unknown";
        Bridge::SubtitleFilePreparation bad(folder+L"/plain.mkv",requests);
        const auto end = GetTickCount64()+5000;
        while (!bad.Ready() && GetTickCount64()<end) Sleep(5);
        if (!bad.Ready() || bad.status!=Bridge::SubtitleReadStatus::Unsupported || bad.result[0].text || bad.result[1].text) return 28;
        { Bridge::SubtitleFilePreparation cancel(folder+L"/plain.mkv",requests); }
        std::cout << "PASS: background source preparation, media/source identity, complete publication and failure fallback\n";
    }
    for (const auto name : {L"plain.mkv", L"zlib.mkv", L"header.mkv", L"pgs.mkv", L"ass.mkv"}) {
        std::wcout << L"Checking " << name << std::endl;
        const auto path = folder + L"/" + name;
        auto catalog = Bridge::ReadMatroskaSubtitles(path, {}, cancelled);
        if (catalog.status != Bridge::SubtitleReadStatus::Ready || catalog.tracks.size() != 2
            || catalog.visitedBlocks || catalog.payloadBytes || catalog.tracks[0].uid != 102
            || catalog.tracks[1].uid != 103 || catalog.tracks[0].number != 2
            || catalog.tracks[0].language != L"eng" || !catalog.tracks[0].supported) return 3;
        auto extracted = Bridge::ReadMatroskaSubtitles(path, {102, 103}, cancelled);
        if (extracted.status != Bridge::SubtitleReadStatus::Ready || extracted.tracks.size() != 2) return 4;
        const bool pgs = extracted.tracks[0].codec == "S_HDMV/PGS";
        const bool ass = extracted.tracks[0].codec == "S_TEXT/ASS";
        if (extracted.status != Bridge::SubtitleReadStatus::Ready || extracted.visitedBlocks < 6
            || extracted.tracks[0].packets.size() != (pgs ? 4 : 2)
            || extracted.tracks[1].packets.size() != (pgs ? 4 : 2)) return 4;
        const auto& first = extracted.tracks[0].packets[0];
        const auto& last = extracted.tracks[0].packets[pgs ? 2 : 1];
        if (first.start != 20000000 || first.stop != 50000000 || last.start != 900000000) return 5;
        if (pgs) {
            if (first.bytes.empty() || first.bytes.front() != 0x16 || extracted.payloadBytes < 10000) return 6;
            if (extracted.tracks[0].packets[1].stop != -1) return 7; // unknown duration stays unknown
            CCritSec lock;
            auto source = Bridge::MakeMatroskaPictureSource(extracted.tracks[0], &lock);
            if (!source) return 17;
            std::vector<uint32_t> pixels(640*360);
            SubPicDesc surface{}; surface.w=640; surface.h=360; surface.bpp=32; surface.pitch=640*4;
            surface.bits=reinterpret_cast<BYTE*>(pixels.data()); surface.vidrect=CRect(0,0,640,360);
            for (const auto now : {30000000ll,910000000ll,30000000ll}) {
                std::fill(pixels.begin(),pixels.end(),0xff000000); RECT box{};
                if (source->Render(surface,now,25,box)!=S_OK || IsRectEmpty(&box)) return 18;
            }
            auto forced = extracted.tracks[0]; forced.forced = true;
            auto forcedSource = Bridge::MakeMatroskaPictureSource(forced,&lock);
            g_bForcedSubtitle = true;
            const auto forcedPosition = forcedSource ? forcedSource->GetStartPosition(30000000,25) : nullptr;
            g_bForcedSubtitle = false;
            if (!forcedPosition) return 29;
        } else {
            if (!ass && (std::string(first.bytes.begin(), first.bytes.end()) != "line 2" || extracted.payloadBytes != 24)) return 8;
            auto source = Bridge::MakeMatroskaTextSource(extracted.tracks[0]);
            if (!source || source->GetCount()!=2 || source->GetAt(1).start!=90000) return 19;
            auto reading = Bridge::MakeSubtitleReadingCopy(*source);
            if (reading->GetStrW(0,false)!=(ass ? L"line 2\nsecond, clause" : L"line 2")) return 20;
            if (ass && (source->GetAt(0).actor!=L"Speaker" || source->GetAt(0).layer!=3
                || source->GetAt(0).readorder!=12 || source->GetAt(0).effect.IsEmpty())) return 21;
            auto unknown = extracted.tracks[0]; unknown.packets[0].stop=-1;
            if (Bridge::MakeMatroskaTextSource(unknown)) return 22;
        }
        auto single = Bridge::ReadMatroskaSubtitles(path, {103}, cancelled);
        if (single.status != Bridge::SubtitleReadStatus::Ready || !single.tracks[0].packets.empty()
            || single.tracks[1].packets.empty()) return 9;
        auto limited = Bridge::ReadMatroskaSubtitles(path, {102, 103}, cancelled, 8);
        if (limited.status != Bridge::SubtitleReadStatus::TooLarge || limited.payloadBytes
            || std::any_of(limited.tracks.begin(), limited.tracks.end(), [](const auto& t) { return !t.packets.empty(); })) return 10;
        auto missing = Bridge::ReadMatroskaSubtitles(path, {2}, cancelled); // number is NOT a UID
        if (missing.status != Bridge::SubtitleReadStatus::Unsupported) return 11;
        cancelled = true;
        if (Bridge::ReadMatroskaSubtitles(path, {102}, cancelled).status != Bridge::SubtitleReadStatus::Cancelled) return 12;
        cancelled = false;
        std::wcout << L"PASS: independent " << name << L" catalog, UID selection, full timeline, payload budget and cancellation\n";
    }
    // Opt-in private movies: log only counts/timing, never names or subtitle
    // contents. Read the first supported UID independently of playback.
    for (int arg = 2; arg < argc; ++arg) {
        auto catalog = Bridge::ReadMatroskaSubtitles(argv[arg], {}, cancelled);
        if (catalog.status != Bridge::SubtitleReadStatus::Ready) return 13;
        auto track = std::find_if(catalog.tracks.begin(), catalog.tracks.end(), [](const auto& t) { return t.supported && t.uid; });
        if (track == catalog.tracks.end()) return 14;
        auto extracted = Bridge::ReadMatroskaSubtitles(argv[arg], {track->uid}, cancelled);
        std::wcout << L"Private media " << arg - 1 << L": status=" << int(extracted.status) << L", tracks=" << catalog.tracks.size()
            << L", payload=" << extracted.payloadBytes << L", visited=" << extracted.visitedBlocks << L"\n";
        if (extracted.status != Bridge::SubtitleReadStatus::Ready) return 15;
        const auto selected = std::find_if(extracted.tracks.begin(), extracted.tracks.end(), [](const auto& t) { return !t.packets.empty(); });
        if (selected == extracted.tracks.end()) return 16;
        CCritSec lock;
        if (selected->codec=="S_HDMV/PGS") {
            if (!Bridge::MakeMatroskaPictureSource(*selected,&lock)) return 23;
        } else if (!Bridge::MakeMatroskaTextSource(*selected)) return 24;
        std::wcout << L"PASS: independent private source " << arg - 1 << L", packets=" << selected->packets.size()
            << L", first_ms=" << selected->packets.front().start / 10000 << L", last_ms=" << selected->packets.back().start / 10000 << L"\n";
    }
    return 0;
}
