#pragma once
#include <cstdlib>
#include <new>
#if defined(_WIN32)
#include <malloc.h>
#pragma warning(push)
#pragma warning(disable:4273)
#endif
namespace {
void* allocateAligned(std::size_t n, std::size_t alignment) {
#if defined(_WIN32)
    return _aligned_malloc(n ? n : 1, alignment);
#else
    void* result = nullptr;
    return posix_memalign(&result, alignment, n ? n : 1) == 0 ? result : nullptr;
#endif
}
void freeAligned(void* p) noexcept {
#if defined(_WIN32)
    _aligned_free(p);
#else
    std::free(p);
#endif
}
}
namespace { thread_local bool countNew=false;thread_local size_t newCount=0;thread_local size_t heapCount=0; }
inline void resetAllocationCounters(){newCount=0;heapCount=0;}
#if defined(_WIN32)
// Interpose the CRT allocator for the whole test executable. Eigen reaches
// malloc/free directly, so counting only C++ new would miss its allocations.
extern "C" {
void* __cdecl malloc(std::size_t n){if(countNew)++heapCount;return _malloc_base(n?n:1);}
void __cdecl free(void* p){_free_base(p);}
void* __cdecl calloc(std::size_t n,std::size_t s){if(countNew)++heapCount;return _calloc_base(n,s);}
void* __cdecl realloc(void* p,std::size_t n){if(countNew)++heapCount;return _realloc_base(p,n);}
}
#pragma warning(pop)
#endif
#if defined(__linux__)
// GNU ld --wrap interposition (link flags in CMakeLists): Eigen reaches
// malloc/free directly, so counting only C++ new would miss its allocations.
extern "C" {
void* __real_malloc(std::size_t);
void* __wrap_malloc(std::size_t n){if(countNew)++heapCount;return __real_malloc(n?n:1);}
void __real_free(void*);
void __wrap_free(void* p){__real_free(p);}
void* __real_calloc(std::size_t,std::size_t);
void* __wrap_calloc(std::size_t n,std::size_t s){if(countNew)++heapCount;return __real_calloc(n,s);}
void* __real_realloc(void*,std::size_t);
void* __wrap_realloc(void* p,std::size_t n){if(countNew)++heapCount;return __real_realloc(p,n);}
}
#endif
void* operator new(std::size_t n){if(countNew)++newCount;if(auto* p=std::malloc(n?n:1))return p;throw std::bad_alloc();}
void* operator new[](std::size_t n){return ::operator new(n);}
void operator delete(void* p) noexcept{std::free(p);}
void operator delete[](void* p) noexcept{std::free(p);}
void operator delete(void* p,std::size_t) noexcept{std::free(p);}
void operator delete[](void* p,std::size_t) noexcept{std::free(p);}
void* operator new(std::size_t n,std::align_val_t alignment){if(countNew)++newCount;if(auto* p=allocateAligned(n,(std::size_t)alignment))return p;throw std::bad_alloc();}
void* operator new[](std::size_t n,std::align_val_t a){return ::operator new(n,a);}
void operator delete(void* p,std::align_val_t) noexcept{freeAligned(p);}
void operator delete[](void* p,std::align_val_t) noexcept{freeAligned(p);}
void operator delete(void* p,std::size_t,std::align_val_t) noexcept{freeAligned(p);}
void operator delete[](void* p,std::size_t,std::align_val_t) noexcept{freeAligned(p);}
