/* Dusk Filters: force-included before every LAV Filters source (MinGW build). */
#pragma once
#ifdef __cplusplus
/* Pull in the C++ library before defining the SAL names it also uses. */
#include <algorithm>
#include <string>
#include <vector>
#include <list>
#include <map>
#include <set>
#include <deque>
#include <queue>
#include <sstream>
#include <regex>
#include <functional>
#include <memory>
#include <mutex>
#include <atomic>
#endif
#include <sal.h>
#include <tchar.h>
/* Old (VS2005-era) SAL annotations used by the DirectShow base classes. */
#define __in
#define __out
#define __inout
#define __in_opt
#define __out_opt
#define __inout_opt
#define __deref_in
#define __deref_out
#define __deref_out_opt
#define __deref_inout_opt
#define __in_ecount(x)
#define __in_ecount_opt(x)
#define __out_ecount(x)
#define __out_ecount_part(x, y)
#define __in_bcount(x)
#define __in_bcount_opt(x)
#define __out_bcount(x)
#define __out_bcount_part(x, y)
#define __inout_ecount_full(x)
#define __field_ecount_opt(x)
#define __format_string
#define __success(x)
#define __range(x, y)
#define __out_range(x, y)
#define __deref_out_range(x, y)
#define __control_entrypoint(x)
#define __analysis_assume(x)
#define AM_NOVTABLE
#include "dusk_amvideo.h"
#ifdef __cplusplus
#include <type_traits>
using std::max;
using std::min;
/* MSVC's min/max macros accept mixed argument types; std::min/max don't.
   These only take part when the two types differ. */
template <class A, class B, class = typename std::enable_if<!std::is_same<A, B>::value>::type>
constexpr typename std::common_type<A, B>::type min(A a, B b) { return b < a ? b : a; }
template <class A, class B, class = typename std::enable_if<!std::is_same<A, B>::value>::type>
constexpr typename std::common_type<A, B>::type max(A a, B b) { return a < b ? b : a; }
#endif
#include "dusk_dvdcopy.h"
#include "dusk_sdkextra.h"
#include "dusk_uuids.h"
/* Mark one function as using a newer instruction set than the file it is
   in (SSE2 in a Pentium III file, SSSE3/SSE4.1 in an SSE2 file).
   Callers must check the CPU first. */
#if defined(__GNUC__)
#define DUSK_TARGET(x) __attribute__((target(x)))
#else
#define DUSK_TARGET(x)
#endif
