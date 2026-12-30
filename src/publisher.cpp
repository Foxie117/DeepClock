#include "publisher.h"
#include <windows.h>
#include <wincrypt.h>
#include <wintrust.h>
#include <softpub.h>
#include <cstdlib>

namespace deepcool {
namespace {
bool matchesLeaf(HANDLE state) noexcept {
    auto* data = WTHelperProvDataFromStateData(state);
    if (!data) return false;
    // The primary signer's leaf is the publisher. Ignore issuers and timestamps.
    auto* signer = WTHelperGetProvSignerFromChain(data, 0, FALSE, 0);
    if (!signer || !signer->csCertChain || !signer->pasCertChain) return false;
    const auto* leaf = signer->pasCertChain[0].pCert;
    if (!leaf) return false;

    constexpr wchar_t expected[] = L"Beijing Deepcool SCI-TECH Co., Ltd.";
    char oid[] = szOID_ORGANIZATION_NAME;
    // Leave one spare character so a truncated longer name cannot match.
    wchar_t org[_countof(expected) + 1]{};
    const DWORD count = CertGetNameStringW(leaf, CERT_NAME_ATTR_TYPE, 0, oid, org, _countof(org));
    constexpr int length = static_cast<int>(_countof(expected) - 1);
    return count == _countof(expected) &&
           CompareStringOrdinal(org, length, expected, length, TRUE) == CSTR_EQUAL;
}
}

bool signedApplication(const wchar_t* path) noexcept {
    if (!path || !*path) return false;
    WINTRUST_FILE_INFO file{};
    file.cbStruct = sizeof(file);
    file.pcwszFilePath = path;
    WINTRUST_DATA trust{};
    trust.cbStruct = sizeof(trust);
    trust.dwUIChoice = WTD_UI_NONE;
    trust.fdwRevocationChecks = WTD_REVOKE_NONE;
    trust.dwUnionChoice = WTD_CHOICE_FILE;
    trust.pFile = &file;
    trust.dwStateAction = WTD_STATEACTION_VERIFY;
    trust.dwProvFlags = WTD_CACHE_ONLY_URL_RETRIEVAL | WTD_REVOCATION_CHECK_NONE;
    GUID action = WINTRUST_ACTION_GENERIC_VERIFY_V2;
    const auto window = static_cast<HWND>(INVALID_HANDLE_VALUE);
    const LONG status = WinVerifyTrust(window, &action, &trust);
    const bool match = status == ERROR_SUCCESS && trust.hWVTStateData && matchesLeaf(trust.hWVTStateData);
    trust.dwStateAction = WTD_STATEACTION_CLOSE;
    WinVerifyTrust(window, &action, &trust);
    return match;
}
}
