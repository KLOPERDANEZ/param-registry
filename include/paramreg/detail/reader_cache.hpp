#ifndef PARAMREG_DETAIL_READER_CACHE_HPP
#define PARAMREG_DETAIL_READER_CACHE_HPP

#include <cstdint>
#include <memory>
#include <vector>

#include "snapshot.hpp"

namespace paramreg {
namespace detail {

// Per-(thread, registry) cache of the last observed snapshot.
//
// `keep` holds a strong reference so `snap` (a raw pointer into it) stays valid;
// `version` records which registry version this cache reflects. When the
// registry's version counter advances, the cache is refreshed on the RARE path.
struct ReaderCache {
    std::shared_ptr<const Snapshot> keep;
    const Snapshot* snap = nullptr;
    std::uint64_t version = UINT64_MAX;
};

// thread_local vector of ReaderCache, indexed by per-Registry id.
//
// Defined as a function-local static to keep the library header-only while
// still giving every thread exactly one instance. The id namespace is global
// and monotonically increasing (never reused), so this vector only ever grows;
// a destroyed Registry simply leaves a stale (harmless) slot behind.
inline std::vector<ReaderCache>& reader_caches() {
    static thread_local std::vector<ReaderCache> t_caches;
    return t_caches;
}

} // namespace detail
} // namespace paramreg

#endif // PARAMREG_DETAIL_READER_CACHE_HPP
