#ifndef PARAMREG_UPDATE_HPP
#define PARAMREG_UPDATE_HPP

#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace paramreg {

using RawKey = std::string;

// A batch of raw string key/value updates coming from a provider.
// Formats (JSON/TOML/XML/YAML) live outside core: an adapter parses a document
// into a key->string map and produces a RawUpdate.
struct RawUpdate {
    std::vector<std::pair<RawKey, std::string>> values;
    // true  => full snapshot: any declared parameter whose key is NOT present
    //          here is reset to its declared default.
    // false => partial update: only listed keys are considered.
    bool full = false;
};

// Sink into which a provider pushes updates. Wired to Registry::applyRaw.
using UpdateSink = std::function<void(const RawUpdate&)>;

// A validator for a declared parameter. Empty => always valid.
template <class T>
using Validator = std::function<bool(const T&)>;

// Policy for how a batch is applied.
enum class ApplyPolicy {
    // Apply every key that succeeds; keys that fail conversion/validation keep
    // their previous value and an error is recorded.
    BestEffort,
    // If ANY key fails conversion/validation, abort the whole batch: publish
    // nothing, every parameter keeps its previous value.
    AllOrNothing,
};

// The set of parameter keys that actually changed in one apply, exposed to
// group subscribers.
class ChangeSet {
public:
    explicit ChangeSet(std::vector<std::string> keys) : keys_(std::move(keys)) {}
    const std::vector<std::string>& keys() const noexcept { return keys_; }
    bool contains(const std::string& key) const {
        for (const auto& k : keys_) {
            if (k == key) return true;
        }
        return false;
    }

private:
    std::vector<std::string> keys_;
};

// Callback for group subscriptions: fires once per apply if any parameter under
// the subscribed prefix changed, receiving the set of changed keys.
using GroupCallback = std::function<void(const ChangeSet&)>;

// Result of an applyRaw call (introspection / error reporting).
struct ApplyResult {
    bool published = false;                             // whether a new snapshot was published
    std::size_t changed = 0;                            // number of parameters whose value changed
    std::vector<std::pair<RawKey, std::string>> errors; // key -> error message
};

} // namespace paramreg

#endif // PARAMREG_UPDATE_HPP
