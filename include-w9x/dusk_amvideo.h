/* VIDEOINFO helpers from the Windows SDK's amvideo.h that MinGW's
   IDL-generated amvideo.h leaves out. Included from dusk_prelude.h. */
#pragma once
#include <windows.h>
#include <strmif.h>
#include <amvideo.h>

#define TRUECOLOR(pbmi) ((TRUECOLORINFO *)(((LPBYTE)&((pbmi)->bmiHeader)) + (pbmi)->bmiHeader.biSize))
#define COLORS(pbmi) ((RGBQUAD *)(((LPBYTE)&((pbmi)->bmiHeader)) + (pbmi)->bmiHeader.biSize))
#define BITMASKS(pbmi) ((DWORD *)(((LPBYTE)&((pbmi)->bmiHeader)) + (pbmi)->bmiHeader.biSize))
#ifndef WIDTHBYTES
#define WIDTHBYTES(bits) ((DWORD)(((bits) + 31) & (~31)) / 8)
#endif
#define DIBWIDTHBYTES(bi) (DWORD) WIDTHBYTES((DWORD)(bi).biWidth * (DWORD)(bi).biBitCount)
#define _DIBSIZE(bi) (DIBWIDTHBYTES(bi) * (DWORD)(bi).biHeight)
#define DIBSIZE(bi) ((bi).biHeight < 0 ? (-1) * (_DIBSIZE(bi)) : _DIBSIZE(bi))
#define BIT_MASKS_MATCH(pbmi1, pbmi2) \
    ((pbmi1)->dwBitMasks[iRED] == (pbmi2)->dwBitMasks[iRED] && \
     (pbmi1)->dwBitMasks[iGREEN] == (pbmi2)->dwBitMasks[iGREEN] && \
     (pbmi1)->dwBitMasks[iBLUE] == (pbmi2)->dwBitMasks[iBLUE])
#define RESET_MASKS(pbmi) (ZeroMemory((PVOID)(pbmi)->dwBitFields, SIZE_MASKS))
#define RESET_HEADER(pbmi) (ZeroMemory((PVOID)(pbmi), SIZE_VIDEOHEADER))
#define RESET_PALETTE(pbmi) (ZeroMemory((PVOID)(pbmi)->bmiColors, SIZE_PALETTE))
#define PALETTISED(pbmi) ((pbmi)->bmiHeader.biBitCount <= iPALETTE)
#define PALETTE_ENTRIES(pbmi) ((DWORD)1 << (pbmi)->bmiHeader.biBitCount)
#define HEADER(pVideoInfo) (&(((VIDEOINFOHEADER *)(pVideoInfo))->bmiHeader))
#define SIZE_EGA_PALETTE (iEGA_COLORS * sizeof(RGBQUAD))
#define SIZE_PALETTE (iPALETTE_COLORS * sizeof(RGBQUAD))
#define SIZE_MASKS (iMASK_COLORS * sizeof(DWORD))
#define SIZE_PREHEADER (FIELD_OFFSET(VIDEOINFOHEADER, bmiHeader))
#define SIZE_VIDEOHEADER (sizeof(BITMAPINFOHEADER) + SIZE_PREHEADER)

static __inline HRESULT SAFE_DIBWIDTHBYTES(const BITMAPINFOHEADER *pbi, DWORD *pcbWidth)
{
    DWORD dw;
    if (!pcbWidth || pbi->biWidth < 0 || pbi->biBitCount <= 0)
        return E_INVALIDARG;
    dw = (DWORD)pbi->biWidth * pbi->biBitCount;
    if (pbi->biBitCount && dw / pbi->biBitCount != (DWORD)pbi->biWidth)
        return E_INVALIDARG;
    if (dw > 0xFFFFFFFF - 31)
        return E_INVALIDARG;
    *pcbWidth = WIDTHBYTES(dw);
    return S_OK;
}

static __inline HRESULT SAFE_DIBSIZE(const BITMAPINFOHEADER *pbi, DWORD *pcbSize)
{
    DWORD dw, dwWidthBytes;
    LONG h;
    HRESULT hr;
    if (!pcbSize)
        return E_INVALIDARG;
    hr = SAFE_DIBWIDTHBYTES(pbi, &dwWidthBytes);
    if (FAILED(hr))
        return hr;
    h = pbi->biHeight < 0 ? -pbi->biHeight : pbi->biHeight;
    if (h < 0)
        return E_INVALIDARG;
    dw = dwWidthBytes * (DWORD)h;
    if (dwWidthBytes && dw / dwWidthBytes != (DWORD)h)
        return E_INVALIDARG;
    *pcbSize = dw;
    return S_OK;
}

#ifdef __cplusplus
extern "C" {
#endif
STDAPI_(BOOL) ContainsPalette(const VIDEOINFOHEADER *pVideoInfo);
STDAPI_(const RGBQUAD *) GetBitmapPalette(const VIDEOINFOHEADER *pVideoInfo);
STDAPI_(DWORD) GetBitmapSize(const BITMAPINFOHEADER *pHeader);
STDAPI_(const GUID) GetBitmapSubtype(const BITMAPINFOHEADER *pbmiHeader);
STDAPI_(WORD) GetBitCount(const GUID *pSubtype);
#ifdef __cplusplus
}
#endif
