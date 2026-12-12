#pragma once

namespace shaper {
using int32_t = __INT32_TYPE__;
using uint32_t = __UINT32_TYPE__;
using int64_t = __INT64_TYPE__;
using uint64_t = __UINT64_TYPE__;

inline int64_t wide(int32_t a, int32_t b) { return int64_t{a} * b; }
}
