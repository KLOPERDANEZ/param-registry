#ifndef PARAMREG_PROVIDERS_ENV_HPP
#define PARAMREG_PROVIDERS_ENV_HPP

// =====================================================================
// EnvProvider — one-shot provider that reads a fixed set of environment
// variables at start() and pushes exactly ONE RawUpdate. The environment is
// treated as static for the process lifetime, so there is no watching.
//
// It uses an EXPLICIT key list (never scans `environ`), which keeps the
// mapping deterministic, avoids the non-portable `extern char **environ`, and
// matches paramreg's declared-key model. Each declared key is mapped to an
// environment variable name by a policy (prefix + uppercase + '.'/'/'->'_')
// that can be replaced by a custom mapper.
//
// Sink discipline (mirrors InMemoryProvider): the provider NEVER invokes the
// sink while holding its mutex — Registry::applyRaw runs arbitrary subscriber
// callbacks and could re-enter the provider. The sink is copied out under the
// lock and invoked afterwards.
// =====================================================================

#include <cctype>
#include <cstdlib>
#include <functional>
#include <mutex>
#include <paramreg/provider.hpp>
#include <paramreg/update.hpp>
#include <string>
#include <utility>
#include <vector>

namespace paramreg {

namespace env_detail {

// Portable environment-variable lookup. Returns true and fills `out` when the
// variable is set (even if empty); returns false when it is absent.
inline bool getenv_portable(const char* name, std::string& out) {
#if defined(_WIN32)
    // std::getenv is flagged unsafe (C4996) and is not thread-safe against
    // SetEnvironmentVariable on MSVC; use the safe duplicating variant.
    char* buf = nullptr;
    std::size_t len = 0;
    if (_dupenv_s(&buf, &len, name) != 0 || buf == nullptr) {
        if (buf != nullptr) std::free(buf);
        return false;
    }
    // len includes the terminating NUL; the payload is len-1 bytes.
    out.assign(buf, len > 0 ? len - 1 : 0);
    std::free(buf);
    return true;
#else
    // Reading a fixed key from the environment; the process treats the
    // environment as static, so this is safe here.
    const char* r = std::getenv(name); // NOLINT(concurrency-mt-unsafe)
    if (r != nullptr) {
        out = r;
        return true;
    }
    return false;
#endif
}

} // namespace env_detail

class EnvProvider final : public IProvider {
public:
    struct Options {
        std::string prefix = "PARAMREG_"; // env var = prefix + transform(key)
        bool full = false;                // false: partial (recommended); true: full snapshot
        bool uppercase = true;            // uppercase the key
        char dot_replacement = '_';       // '.' / '/' in key -> this char in env name
    };

    // Explicit key set: only these param keys are looked up. Deterministic; no
    // scanning of the environment.
    explicit EnvProvider(std::vector<std::string> keys) : keys_(std::move(keys)) {}
    EnvProvider(std::vector<std::string> keys, Options opts)
        : keys_(std::move(keys)), opts_(std::move(opts)) {}

    // Custom mapper overriding the default policy: key -> env var name.
    EnvProvider(std::vector<std::string> keys,
                std::function<std::string(const std::string&)> mapper)
        : keys_(std::move(keys)), mapper_(std::move(mapper)) {}
    EnvProvider(std::vector<std::string> keys,
                std::function<std::string(const std::string&)> mapper, Options opts)
        : keys_(std::move(keys)), mapper_(std::move(mapper)), opts_(std::move(opts)) {}

    // Reads the environment and pushes one RawUpdate. No-op if already started
    // or if the sink is null.
    void start(UpdateSink sink) override {
        UpdateSink local_sink;
        RawUpdate u;
        {
            std::lock_guard<std::mutex> g(mtx_);
            if (started_ || !sink) return;
            sink_ = std::move(sink);
            started_ = true;
            local_sink = sink_;

            u.full = opts_.full;
            u.values.reserve(keys_.size());
            for (const auto& key : keys_) {
                const std::string env_name = mapper_ ? mapper_(key) : default_env_name(key, opts_);
                std::string value;
                if (env_detail::getenv_portable(env_name.c_str(), value)) {
                    u.values.emplace_back(key, std::move(value));
                }
            }
        }
        if (local_sink) local_sink(u);
    }

    // Clears the sink; nothing else to tear down. Idempotent.
    void stop() noexcept override {
        std::lock_guard<std::mutex> g(mtx_);
        started_ = false;
        sink_ = nullptr;
    }

    // Default mapping policy, exposed static so tests/users can reuse it.
    static std::string default_env_name(const std::string& key, const Options& o) {
        std::string name = o.prefix;
        name.reserve(o.prefix.size() + key.size());
        for (char c : key) {
            if (c == '.' || c == '/') {
                name.push_back(o.dot_replacement);
            } else if (o.uppercase) {
                name.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
            } else {
                name.push_back(c);
            }
        }
        return name;
    }

private:
    std::vector<std::string> keys_;
    std::function<std::string(const std::string&)> mapper_; // empty => default policy
    Options opts_{};
    std::mutex mtx_;
    UpdateSink sink_;
    bool started_ = false;
};

} // namespace paramreg

#endif // PARAMREG_PROVIDERS_ENV_HPP
