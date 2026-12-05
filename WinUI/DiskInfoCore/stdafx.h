// Precompiled-header replacement used to build the CrystalDiskInfo S.M.A.R.T. engine
// (AtaSmart.cpp and friends) without MFC, so it can be linked into the WinUI 3 front-end.
// Only the small MFC surface the engine actually uses is provided here.
#pragma once

#ifndef WINVER
#define WINVER 0x0A00
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif

#define _ATL_CSTRING_EXPLICIT_CONSTRUCTORS

#include <windows.h>
#include <winioctl.h>
#include <tchar.h>
#include <atlstr.h>
#include <comutil.h>
#include <vector>

template<class TYPE, class ARG_TYPE = const TYPE&>
class CArray
{
public:
    INT_PTR GetCount() const { return static_cast<INT_PTR>(m_data.size()); }
    INT_PTR GetSize() const { return GetCount(); }
    INT_PTR GetUpperBound() const { return GetCount() - 1; }
    BOOL IsEmpty() const { return m_data.empty(); }
    INT_PTR Add(ARG_TYPE element) { m_data.push_back(element); return GetCount() - 1; }
    TYPE& GetAt(INT_PTR index) { return m_data[static_cast<size_t>(index)]; }
    const TYPE& GetAt(INT_PTR index) const { return m_data[static_cast<size_t>(index)]; }
    void SetAt(INT_PTR index, ARG_TYPE element) { m_data[static_cast<size_t>(index)] = element; }
    TYPE& ElementAt(INT_PTR index) { return GetAt(index); }
    TYPE& operator[](INT_PTR index) { return GetAt(index); }
    const TYPE& operator[](INT_PTR index) const { return GetAt(index); }
    TYPE* GetData() { return m_data.data(); }
    const TYPE* GetData() const { return m_data.data(); }
    void RemoveAll() { m_data.clear(); }
    void RemoveAt(INT_PTR index, INT_PTR count = 1)
    {
        m_data.erase(m_data.begin() + index, m_data.begin() + index + count);
    }
    void InsertAt(INT_PTR index, ARG_TYPE element, INT_PTR count = 1)
    {
        m_data.insert(m_data.begin() + index, static_cast<size_t>(count), element);
    }
    void SetSize(INT_PTR size, INT_PTR = -1) { m_data.resize(static_cast<size_t>(size)); }
    void Copy(const CArray& other) { m_data = other.m_data; }
    INT_PTR Append(const CArray& other)
    {
        INT_PTR old = GetCount();
        m_data.insert(m_data.end(), other.m_data.begin(), other.m_data.end());
        return old;
    }

private:
    std::vector<TYPE> m_data;
};

class CStringArray : public CArray<CString, const CString&>
{
public:
    using CArray<CString, const CString&>::Add;
    INT_PTR Add(LPCTSTR text) { return Add(CString(text)); }
};

inline int AfxMessageBox(LPCTSTR text, UINT type = MB_OK, UINT = 0)
{
    return MessageBox(nullptr, text, _T("CrystalDiskInfo"), type);
}

inline BOOL AfxExtractSubString(CString& result, LPCTSTR fullString, int subString, TCHAR separator = _T('\n'))
{
    result.Empty();
    if (fullString == nullptr)
    {
        return FALSE;
    }
    while (subString--)
    {
        fullString = _tcschr(fullString, separator);
        if (fullString == nullptr)
        {
            return FALSE;
        }
        fullString++;
    }
    LPCTSTR end = _tcschr(fullString, separator);
    int length = end == nullptr ? static_cast<int>(_tcslen(fullString)) : static_cast<int>(end - fullString);
    result = CString(fullString, length);
    return TRUE;
}

#include "CommonFx.h"
#include "UtilityFx.h"
#include "CompileOptions.h"

#pragma warning(disable : 4996)

#define PRODUCT_NAME        _T("CrystalDiskInfo")
#define PRODUCT_VERSION     L"9.9.5"
#define PRODUCT_COPY_YEAR   L"2008-2026"

#define CERTNAME_JMS56X     L"Open Source Developer, Noriyuki Miyazaki"
#define CERTNAME_JMB39X     L"Open Source Developer, Noriyuki Miyazaki"
#define CERTNAME_JMS586_20  L"Open Source Developer, Noriyuki Miyazaki"
#define CERTNAME_JMS586_40  L"Open Source Developer, Noriyuki MIYAZAKI"
#define CERTNAME_JMS59X     L"CrystalMark Inc."
