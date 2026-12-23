/* Dusk: stand-in for MSVC's Parallel Patterns Library. Windows 9x machines
   have one CPU, so parallel_for runs the iterations in order. */
#pragma once
namespace Concurrency {
template <class I, class F> void parallel_for(I first, I last, const F &f)
{
    for (I i = first; i < last; ++i)
        f(i);
}
} // namespace Concurrency
