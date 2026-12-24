// NDK r28 libc++ lacks the C++20 integral atomic_ref operations used by FEXCore.
#pragma once
#ifdef __cplusplus
#include <atomic>
namespace ocha_ndk {
#ifdef __cpp_lib_atomic_ref
using std::atomic_ref;
#else
using std::memory_order;
using std::memory_order_acq_rel;
using std::memory_order_acquire;
using std::memory_order_relaxed;
using std::memory_order_release;
using std::memory_order_seq_cst;
template <typename T> class atomic_ref {
    T *p;
    using O = memory_order;

  public:
    explicit atomic_ref(T &v) : p(&v) {}
    T load(O o = memory_order_seq_cst) const { return __atomic_load_n(p, int(o)); }
    void store(T x, O o = memory_order_seq_cst) const { __atomic_store_n(p, x, int(o)); }
    T fetch_add(T x, O o = memory_order_seq_cst) const { return __atomic_fetch_add(p, x, int(o)); }
    T fetch_sub(T x, O o = memory_order_seq_cst) const { return __atomic_fetch_sub(p, x, int(o)); }
    T fetch_or(T x, O o = memory_order_seq_cst) const { return __atomic_fetch_or(p, x, int(o)); }
    T fetch_and(T x, O o = memory_order_seq_cst) const { return __atomic_fetch_and(p, x, int(o)); }
    bool compare_exchange_strong(T &a, T b, O o, O f) const {
        return __atomic_compare_exchange_n(p, &a, b, false, int(o), int(f));
    }
    bool compare_exchange_strong(T &a, T b, O o = memory_order_seq_cst) const {
        return compare_exchange_strong(a, b, o,
                                       o == memory_order_acq_rel   ? memory_order_acquire
                                       : o == memory_order_release ? memory_order_relaxed
                                                                   : o);
    }
};
#endif
} // namespace ocha_ndk
#endif
