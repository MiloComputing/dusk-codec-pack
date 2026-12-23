/* Minimal ATL subset for building LAV Filters with MinGW: string conversion
   helpers and CComPtr/CComQIPtr. */
#pragma once
#include <windows.h>
#include <unknwn.h>
#include <stdlib.h>

namespace ATL {

class CA2W {
  public:
    explicit CA2W(LPCSTR s, UINT cp = CP_ACP) : m_p(NULL) { init(s, cp); }
    ~CA2W() { free(m_p); }
    operator LPWSTR() const { return m_p; }
  private:
    void init(LPCSTR s, UINT cp)
    {
        if (!s) return;
        int n = MultiByteToWideChar(cp, 0, s, -1, NULL, 0);
        if (n <= 0) n = 1;
        m_p = (LPWSTR)calloc(n, sizeof(WCHAR));
        if (m_p) MultiByteToWideChar(cp, 0, s, -1, m_p, n);
    }
    CA2W(const CA2W &);
    CA2W &operator=(const CA2W &);
    LPWSTR m_p;
};

class CW2A {
  public:
    explicit CW2A(LPCWSTR s, UINT cp = CP_ACP) : m_p(NULL) { init(s, cp); }
    ~CW2A() { free(m_p); }
    operator LPSTR() const { return m_p; }
  private:
    void init(LPCWSTR s, UINT cp)
    {
        if (!s) return;
        int n = WideCharToMultiByte(cp, 0, s, -1, NULL, 0, NULL, NULL);
        if (n <= 0) n = 1;
        m_p = (LPSTR)calloc(n, 1);
        if (m_p) WideCharToMultiByte(cp, 0, s, -1, m_p, n, NULL, NULL);
    }
    CW2A(const CW2A &);
    CW2A &operator=(const CW2A &);
    LPSTR m_p;
};

typedef CA2W CA2CW;
typedef CW2A CW2CA;
#ifdef UNICODE
typedef CA2W CA2T;
typedef CW2A CT2A;
#endif

template <class T> class CComPtr {
  public:
    CComPtr() : p(NULL) {}
    CComPtr(T *lp) : p(lp) { if (p) p->AddRef(); }
    CComPtr(const CComPtr<T> &o) : p(o.p) { if (p) p->AddRef(); }
    ~CComPtr() { if (p) p->Release(); }
    void Release() { T *t = p; if (t) { p = NULL; t->Release(); } }
    operator T *() const { return p; }
    T &operator*() const { return *p; }
    T **operator&() { return &p; }
    T *operator->() const { return p; }
    bool operator!() const { return p == NULL; }
    bool operator==(T *o) const { return p == o; }
    T *operator=(T *lp) { if (lp) lp->AddRef(); if (p) p->Release(); p = lp; return p; }
    T *operator=(const CComPtr<T> &o) { return *this = o.p; }
    void Attach(T *lp) { if (p) p->Release(); p = lp; }
    T *Detach() { T *t = p; p = NULL; return t; }
    HRESULT CopyTo(T **pp) { if (!pp) return E_POINTER; *pp = p; if (p) p->AddRef(); return S_OK; }
    template <class Q> HRESULT QueryInterface(Q **pp) const { return p->QueryInterface(__uuidof(Q), (void **)pp); }
    HRESULT CoCreateInstance(REFCLSID clsid, LPUNKNOWN outer = NULL, DWORD ctx = CLSCTX_ALL)
    {
        return ::CoCreateInstance(clsid, outer, ctx, __uuidof(T), (void **)&p);
    }
    T *p;
};

template <class T> class CComQIPtr : public CComPtr<T> {
  public:
    CComQIPtr() {}
    CComQIPtr(T *lp) : CComPtr<T>(lp) {}
    CComQIPtr(IUnknown *lp) { if (lp) lp->QueryInterface(__uuidof(T), (void **)&this->p); }
    T *operator=(T *lp) { return CComPtr<T>::operator=(lp); }
    T *operator=(IUnknown *lp)
    {
        this->Release();
        if (lp) lp->QueryInterface(__uuidof(T), (void **)&this->p);
        return this->p;
    }
};

} // namespace ATL

#ifndef _ATL_NO_AUTOMATIC_NAMESPACE
using namespace ATL;
#endif
