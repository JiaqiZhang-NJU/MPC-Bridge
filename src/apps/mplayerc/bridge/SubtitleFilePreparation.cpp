// SPDX-License-Identifier: GPL-3.0-or-later
#include "stdafx.h"
#include "SubtitleFilePreparation.h"
#include "SubtitleTextSource.h"
#include <condition_variable>
#include <mutex>
#include <optional>
#include <chrono>

namespace Bridge {
namespace {
// One owned worker and one latest pending request bound resource use during
// rapid source replacement. Neither thread captures the frame or a UI handle.
class PreparationExecutor {
    struct Job {
        std::shared_ptr<std::atomic<bool>> cancelled;
        std::function<void()> run, discard;
    };
    std::mutex mutex;
    std::condition_variable wake, drained;
    std::optional<Job> pending;
    std::shared_ptr<std::atomic<bool>> active;
    bool stopping = false, monitorStopped = false;
    std::thread worker, monitor;
public:
    PreparationExecutor() {
        worker = std::thread([this] {
            for (;;) {
                std::optional<Job> job;
                { std::unique_lock<std::mutex> lock(mutex);
                    wake.wait(lock,[&] { return stopping || pending.has_value(); });
                    if (!pending) break;
                    job = std::move(pending); pending.reset(); active = job->cancelled;
                }
                job->run();
                job.reset(); // large sources are reclaimed off the UI thread
                { std::lock_guard<std::mutex> lock(mutex); active.reset(); drained.notify_all(); }
            }
        });
        try {
            monitor = std::thread([this] {
                std::unique_lock<std::mutex> lock(mutex);
                while (!monitorStopped) {
                    // Retry closes the check-to-ReadFile race and interrupts
                    // a synchronous read which began after cancellation.
                    if (active && active->load()) {
                        CancelSynchronousIo(worker.native_handle());
                        wake.wait_for(lock,std::chrono::milliseconds(10));
                    } else wake.wait(lock); // no polling while idle or playing normally
                }
            });
        } catch (...) {
            { std::lock_guard<std::mutex> lock(mutex); stopping = true; }
            wake.notify_all(); worker.join(); throw;
        }
    }
    ~PreparationExecutor() {
        { std::lock_guard<std::mutex> lock(mutex);
            stopping = true;
            if (active) *active = true;
            if (pending) { *pending->cancelled = true; pending->discard(); pending.reset(); }
        }
        wake.notify_all(); worker.join();
        { std::lock_guard<std::mutex> lock(mutex); monitorStopped = true; }
        wake.notify_all(); monitor.join();
    }
    void Submit(std::shared_ptr<std::atomic<bool>> cancelled, std::function<void()> run, std::function<void()> discard) {
        { std::lock_guard<std::mutex> lock(mutex);
            if (pending) { *pending->cancelled = true; pending->discard(); }
            pending = Job{std::move(cancelled),std::move(run),std::move(discard)};
        }
        wake.notify_all();
    }
    void Cancel(const std::shared_ptr<std::atomic<bool>>& flag) {
        { std::lock_guard<std::mutex> lock(mutex); *flag = true; }
        wake.notify_all();
    }
    bool Drain(unsigned milliseconds) {
        std::unique_lock<std::mutex> lock(mutex);
        return drained.wait_for(lock,std::chrono::milliseconds(milliseconds),[&] { return !active && !pending; });
    }
};
PreparationExecutor& Executor() { static PreparationExecutor executor; return executor; }
}
struct SubtitleFilePreparation::State {
    std::wstring path;
    std::array<SubtitleFileRequest,2> requests;
    Reader reader;
    std::shared_ptr<std::atomic<bool>> cancel = std::make_shared<std::atomic<bool>>(false);
    std::atomic<bool> done{false};
    std::atomic<SubtitlePreparationPhase> phase{SubtitlePreparationPhase::Queued};
    std::atomic<int64_t> scannedTime{0};
    SubtitleReadStatus status = SubtitleReadStatus::Unsupported;
    std::array<PreparedFileSubtitle,2> result;
    void Run() noexcept;
};
SubtitleFilePreparation::SubtitleFilePreparation(std::wstring file, const std::array<SubtitleFileRequest,2>& selected, Reader inputReader)
    : state(std::make_shared<State>()), scannedTime(state->scannedTime), status(state->status), result(state->result) {
    state->path = std::move(file); state->requests = selected; state->reader = std::move(inputReader);
    auto owned = state;
    Executor().Submit(owned->cancel,[owned] { owned->Run(); },[owned] {
        owned->status = SubtitleReadStatus::Cancelled; owned->phase = SubtitlePreparationPhase::Complete;
        owned->done.store(true,std::memory_order_release);
    });
}
SubtitleFilePreparation::~SubtitleFilePreparation() {
    Executor().Cancel(state->cancel);
}
bool SubtitleFilePreparation::Ready() const { return state->done.load(std::memory_order_acquire); }
SubtitlePreparationPhase SubtitleFilePreparation::Phase() const { return state->phase.load(); }
bool SubtitleFilePreparation::Drain(unsigned milliseconds) { return Executor().Drain(milliseconds); }
bool SubtitleFilePreparation::Update(std::unique_ptr<SubtitleFilePreparation>& current, const std::wstring& file,
    const std::array<SubtitleFileRequest,2>& selected) {
    if (current && current->Matches(file, selected)) return false;
    // Retire stale results even when no new MKV read is needed.
    current.reset();
    bool any = false;
    for (const auto& request : selected) {
        if (request.key.empty()) continue;
        if (request.codec.empty()) return false;
        any = true;
    }
    if (!any) return false;
    current = std::make_unique<SubtitleFilePreparation>(file,selected);
    return true;
}
bool SubtitleFilePreparation::Matches(const std::wstring& file, const std::array<SubtitleFileRequest,2>& selected) const {
    if (file != state->path) return false;
    for (int i=0;i<2;++i) if (state->requests[i].key != selected[i].key || state->requests[i].codec != selected[i].codec
        || state->requests[i].nativeName != selected[i].nativeName) return false;
    return true;
}
void SubtitleFilePreparation::State::Run() noexcept {
    const auto& cancelled = *cancel;
    try {
        if (cancelled) { status = SubtitleReadStatus::Cancelled; phase = SubtitlePreparationPhase::Complete;
            done.store(true,std::memory_order_release); return; }
        phase = SubtitlePreparationPhase::Catalog;
        const auto catalog = reader(path, {}, cancelled, 128ull*1024*1024, nullptr);
        status = catalog.status;
        if (status == SubtitleReadStatus::Ready && !cancelled) {
            std::vector<uint64_t> uids;
            for (int i=0;i<2;++i) {
                if (requests[i].key.empty()) continue;
                uint64_t match = 0;
                for (const auto& track : catalog.tracks) {
                    const bool ass = (track.codec == "S_TEXT/ASS" || track.codec == "S_TEXT/SSA")
                        && (requests[i].codec == "S_TEXT/ASS" || requests[i].codec == "S_TEXT/SSA");
                    if (!track.supported || track.name.empty() || (!ass && track.codec != requests[i].codec)) continue;
                    auto suffix = track.name;
                    if (track.isDefault && track.forced) suffix += L" [Default, Forced]";
                    else if (track.forced) suffix += L" [Forced]";
                    else if (track.isDefault) suffix += L" [Default]";
                    const auto& name = requests[i].nativeName;
                    // The native pin prepends a localized language. Match the
                    // complete track-name suffix, not a substring/ordinal.
                    if (name != suffix && (name.size() < suffix.size()+2
                        || name.compare(name.size()-suffix.size(),suffix.size(),suffix)
                        || name.compare(name.size()-suffix.size()-2,2,L", "))) continue;
                    if (match) { match = 0; break; } // ambiguous: retain native source
                    match = track.uid;
                }
                if (!match) { status = SubtitleReadStatus::Unsupported; break; }
                result[i].uid = match; uids.push_back(match);
            }
            if (status == SubtitleReadStatus::Ready) {
                phase = SubtitlePreparationPhase::Packets;
                auto extracted = reader(path, uids, cancelled, 256ull*1024*1024, &scannedTime);
                status = extracted.status;
                if (status == SubtitleReadStatus::Ready && extracted.sourceVersion != catalog.sourceVersion) status = SubtitleReadStatus::SourceChanged;
                phase = SubtitlePreparationPhase::Decoding;
                if (status == SubtitleReadStatus::Ready) for (int i=0;i<2;++i) {
                    if (!result[i].uid) continue;
                    const auto track = std::find_if(extracted.tracks.begin(),extracted.tracks.end(),[&](const auto& t) { return t.uid == result[i].uid; });
                    if (track == extracted.tracks.end() || cancelled) { status = SubtitleReadStatus::Cancelled; break; }
                    if (track->codec == "S_HDMV/PGS") result[i].picture = static_cast<ISubStream*>(MakeMatroskaPictureSource(*track,nullptr,cancelled).p);
                    else if (auto source = MakeMatroskaTextSource(*track,cancelled)) result[i].text = MakeSubtitleReadingCopy(*source,&cancelled);
                    if (!result[i].picture && !result[i].text) { status = SubtitleReadStatus::Unsupported; break; }
                }
            }
        }
    } catch (...) { status = SubtitleReadStatus::ReadError; }
    if (cancelled) status = SubtitleReadStatus::Cancelled;
    if (status != SubtitleReadStatus::Ready) result = {};
    phase = SubtitlePreparationPhase::Complete;
    done.store(true,std::memory_order_release);
}
}
