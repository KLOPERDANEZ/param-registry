#ifndef PARAMREG_PROVIDERS_FILE_HPP
#define PARAMREG_PROVIDERS_FILE_HPP

// =====================================================================
// FileProvider — loads a file into key/value pairs via an injected parser
// (formats stay OUT of core), pushes one RawUpdate at start(), and OPTIONALLY
// polls the file's mtime on a background thread, pushing a RawUpdate on change.
//
// Threading / lifetime discipline (mirrors InMemoryProvider + std::thread):
//   * The provider NEVER invokes the sink while holding its mutex — the sink
//     wires into Registry::applyRaw, which runs arbitrary subscriber callbacks.
//   * The poll thread waits on a condition_variable under the mutex, so stop()/
//     the destructor notify then join OUTSIDE the mutex (joining under the lock
//     would deadlock, since poll_loop reacquires it).
//   * stop() is idempotent; ~FileProvider() calls stop() for clean RAII join.
// =====================================================================

#include <sys/stat.h>
#include <sys/types.h>

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <fstream>
#include <functional>
#include <mutex>
#include <paramreg/provider.hpp>
#include <paramreg/update.hpp>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace paramreg {

// Parser: raw file bytes -> list of key/value. Throws on parse error (the
// provider swallows it, routing to the optional error callback). The default
// parser is a lenient KEY=VALUE reader with '#' line comments.
using FileParser =
    std::function<std::vector<std::pair<std::string, std::string>>(const std::string& contents)>;

namespace file_detail {

// Returns an mtime in nanoseconds. Sets `exists` to false (and returns 0) when
// the path cannot be stat'd.
inline long long mtime_ns(const std::string& path, bool& exists) {
#if defined(_WIN32)
    struct __stat64 st;
    if (::_stat64(path.c_str(), &st) != 0) {
        exists = false;
        return 0;
    }
    exists = true;
    // Second resolution is acceptable for polling.
    return static_cast<long long>(st.st_mtime) * 1000000000LL;
#else
    struct stat st {};
    if (::stat(path.c_str(), &st) != 0) {
        exists = false;
        return 0;
    }
    exists = true;
#if defined(__APPLE__)
    return static_cast<long long>(st.st_mtimespec.tv_sec) * 1000000000LL +
           static_cast<long long>(st.st_mtimespec.tv_nsec);
#elif defined(st_mtime) || defined(_STATBUF_ST_NSEC) || defined(__USE_XOPEN2K8) || \
    defined(__linux__)
    return static_cast<long long>(st.st_mtim.tv_sec) * 1000000000LL +
           static_cast<long long>(st.st_mtim.tv_nsec);
#else
    return static_cast<long long>(st.st_mtime) * 1000000000LL;
#endif
#endif
}

// Trim leading/trailing spaces and tabs.
inline std::string trim(const std::string& s) {
    const char* ws = " \t";
    const std::size_t begin = s.find_first_not_of(ws);
    if (begin == std::string::npos) return std::string();
    const std::size_t end = s.find_last_not_of(ws);
    return s.substr(begin, end - begin + 1);
}

} // namespace file_detail

class FileProvider final : public IProvider {
public:
    struct Options {
        bool watch = false;                            // enable background mtime polling
        std::chrono::milliseconds poll_interval{1000}; // poll cadence when watch=true
        bool full = true;                              // file is authoritative -> full snapshot
        bool push_on_missing_file = true;              // missing file at start -> push empty/skip
    };

    explicit FileProvider(std::string path) : path_(std::move(path)), parser_(default_parser()) {}
    FileProvider(std::string path, FileParser parser)
        : path_(std::move(path)), parser_(std::move(parser)) {}
    FileProvider(std::string path, FileParser parser, Options opts)
        : path_(std::move(path)), parser_(std::move(parser)), opts_(opts) {}

    // Optional error sink for parse/IO errors (never throws out of the poll
    // thread). Set before start().
    void set_error_callback(std::function<void(const std::string&)> on_error) {
        std::lock_guard<std::mutex> g(mtx_);
        on_error_ = std::move(on_error);
    }

    // Initial load + push; if watch, spawn the poll thread AFTER the initial
    // push so ordering is deterministic. No-op if already started.
    void start(UpdateSink sink) override {
        UpdateSink local_sink;
        RawUpdate u;
        bool push = false;
        bool spawn = false;
        {
            std::lock_guard<std::mutex> g(mtx_);
            if (started_) return;
            if (!sink) return;
            sink_ = std::move(sink);
            started_ = true;
            stopping_ = false;

            bool exists = false;
            last_mtime_ = file_detail::mtime_ns(path_, exists);
            last_existed_ = exists;

            if (build_update_locked(u)) {
                push = true;
                local_sink = sink_;
            }
            spawn = opts_.watch;
        }
        if (push && local_sink) local_sink(u);
        if (spawn) {
            thread_ = std::thread(&FileProvider::poll_loop, this);
        }
    }

    // Signal stop, join the thread, clear the sink. Idempotent and safe to call
    // from the destructor.
    void stop() noexcept override {
        {
            std::lock_guard<std::mutex> g(mtx_);
            if (!started_ && !thread_.joinable()) return;
            stopping_ = true;
            started_ = false;
            sink_ = nullptr;
        }
        cv_.notify_all();
        if (thread_.joinable()) thread_.join();
    }

    ~FileProvider() override { stop(); }

    // KEY=VALUE parser: trims ws, '#' line comments, blank lines skipped, lines
    // with no '=' skipped silently (swallow parse noise).
    static FileParser default_parser() {
        return [](const std::string& contents) {
            std::vector<std::pair<std::string, std::string>> out;
            std::size_t pos = 0;
            const std::size_t n = contents.size();
            while (pos <= n) {
                std::size_t nl = contents.find('\n', pos);
                std::string line = (nl == std::string::npos) ? contents.substr(pos)
                                                             : contents.substr(pos, nl - pos);
                if (!line.empty() && line.back() == '\r') line.pop_back();

                const std::string trimmed = file_detail::trim(line);
                if (!trimmed.empty() && trimmed.front() != '#') {
                    const std::size_t eq = trimmed.find('=');
                    if (eq != std::string::npos) {
                        std::string key = file_detail::trim(trimmed.substr(0, eq));
                        std::string value = file_detail::trim(trimmed.substr(eq + 1));
                        if (!key.empty()) out.emplace_back(std::move(key), std::move(value));
                    }
                }

                if (nl == std::string::npos) break;
                pos = nl + 1;
            }
            return out;
        };
    }

    // Manual re-read (e.g. tests, or a SIGHUP handler) without watching. Reads,
    // parses, and pushes once if started. Errors route to the error callback.
    void reload() {
        UpdateSink local_sink;
        RawUpdate u;
        bool push = false;
        {
            std::lock_guard<std::mutex> g(mtx_);
            if (!started_) return;
            bool exists = false;
            last_mtime_ = file_detail::mtime_ns(path_, exists);
            last_existed_ = exists;
            if (build_update_locked(u)) {
                push = true;
                local_sink = sink_;
            }
        }
        if (push && local_sink) local_sink(u);
    }

private:
    // Reads + parses the file into `u`. Returns true when `u` should be pushed.
    // Caller must hold mtx_ (uses parser_/opts_/on_error_ and reports errors).
    // Never invokes the sink.
    bool build_update_locked(RawUpdate& u) {
        std::string contents;
        const bool readable = read_file(contents);
        if (!readable) {
            // Missing/unreadable file. With full=true and push_on_missing_file
            // we push an empty full snapshot (resets every declared param to its
            // default). Otherwise we skip.
            if (opts_.push_on_missing_file) {
                u.values.clear();
                u.full = opts_.full;
                return true;
            }
            return false;
        }
        try {
            auto pairs = parser_(contents);
            u.values.assign(std::make_move_iterator(pairs.begin()),
                            std::make_move_iterator(pairs.end()));
            u.full = opts_.full;
            return true;
        } catch (const std::exception& e) {
            report_error_locked(std::string("parse error: ") + e.what());
        } catch (...) {
            report_error_locked("parse error: unknown exception");
        }
        return false;
    }

    void report_error_locked(const std::string& msg) {
        if (on_error_) {
            // on_error_ is user code; call it without recursing into the sink.
            // It runs under mtx_, but it must not re-enter this provider (which
            // would deadlock) — same contract as any locked callback.
            on_error_(msg);
        }
    }

    void poll_loop() {
        for (;;) {
            RawUpdate u;
            UpdateSink local_sink;
            bool push = false;
            {
                std::unique_lock<std::mutex> lock(mtx_);
                cv_.wait_for(lock, opts_.poll_interval, [this] { return stopping_; });
                if (stopping_) break;

                bool exists = false;
                const long long m = file_detail::mtime_ns(path_, exists);
                if (exists != last_existed_ || m != last_mtime_) {
                    last_existed_ = exists;
                    last_mtime_ = m;
                    if (started_ && build_update_locked(u)) {
                        push = true;
                        local_sink = sink_;
                    }
                }
            }
            if (push && local_sink) local_sink(u);
        }
    }

    // Reads the whole file into `out`. Returns false if unreadable/missing.
    bool read_file(std::string& out) const {
        std::ifstream in(path_, std::ios::binary);
        if (!in) return false;
        std::ostringstream ss;
        ss << in.rdbuf();
        out = ss.str();
        return true;
    }

    std::string path_;
    FileParser parser_;
    Options opts_{};
    std::function<void(const std::string&)> on_error_;

    std::mutex mtx_;
    std::condition_variable cv_;
    UpdateSink sink_;
    bool started_ = false;
    bool stopping_ = false;
    std::thread thread_;
    long long last_mtime_ = 0;
    bool last_existed_ = false;
};

} // namespace paramreg

#endif // PARAMREG_PROVIDERS_FILE_HPP
