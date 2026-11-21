// Auth/Auth.cpp
#include "pch.h"

#include "Auth.h"


#include <bcrypt.h>
#include <shlobj.h>

#include <cwctype>
#include <fstream>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>

// ---- Helpers ----

namespace
{
constexpr ULONG kPbkdf2Iterations = 210000;
constexpr size_t kSaltBytes = 16;
constexpr size_t kHashBytes = 32;

std::string ToUtf8(const std::wstring &text)
{
    if (text.empty())
        return {};
    const int need = WideCharToMultiByte(CP_UTF8, 0, text.data(), (int)text.size(), nullptr, 0,
                                         nullptr, nullptr);
    std::string out(need > 0 ? need : 0, '\0');
    if (need > 0)
        WideCharToMultiByte(CP_UTF8, 0, text.data(), (int)text.size(), out.data(), need, nullptr,
                            nullptr);
    return out;
}

std::wstring FromUtf8(const std::string &text)
{
    if (text.empty())
        return {};
    const int need = MultiByteToWideChar(CP_UTF8, 0, text.data(), (int)text.size(), nullptr, 0);
    std::wstring out(need > 0 ? need : 0, L'\0');
    if (need > 0)
        MultiByteToWideChar(CP_UTF8, 0, text.data(), (int)text.size(), out.data(), need);
    return out;
}

std::wstring Lower(std::wstring text)
{
    for (wchar_t &c : text)
        c = (wchar_t)towlower(c);
    return text;
}

std::wstring Trim(const std::wstring &text)
{
    size_t a = 0, b = text.size();
    while (a < b && iswspace(text[a]))
        ++a;
    while (b > a && iswspace(text[b - 1]))
        --b;
    return text.substr(a, b - a);
}

std::string Hex(const std::vector<unsigned char> &bytes)
{
    static const char digits[] = "0123456789abcdef";
    std::string out;
    for (unsigned char b : bytes)
    {
        out += digits[b >> 4];
        out += digits[b & 15];
    }
    return out;
}

std::vector<unsigned char> Unhex(const std::string &text)
{
    std::vector<unsigned char> out;
    auto value = [](char c) -> int
    {
        if (c >= '0' && c <= '9')
            return c - '0';
        if (c >= 'a' && c <= 'f')
            return c - 'a' + 10;
        return -1;
    };
    for (size_t i = 0; i + 1 < text.size(); i += 2)
    {
        const int hi = value(text[i]), lo = value(text[i + 1]);
        if (hi < 0 || lo < 0)
            return {};
        out.push_back((unsigned char)(hi * 16 + lo));
    }
    return out;
}

bool Random(void *buffer, size_t size)
{
    return BCRYPT_SUCCESS(BCryptGenRandom(nullptr, (PUCHAR)buffer, (ULONG)size,
                                          BCRYPT_USE_SYSTEM_PREFERRED_RNG));
}

bool DeriveHash(const std::wstring &password, const std::vector<unsigned char> &salt,
                ULONG iterations, std::vector<unsigned char> &hash)
{
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    if (!BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr,
                                                    BCRYPT_ALG_HANDLE_HMAC_FLAG)))
        return false;
    std::string secret = ToUtf8(password);
    hash.assign(kHashBytes, 0);
    const NTSTATUS status = BCryptDeriveKeyPBKDF2(
        algorithm, (PUCHAR)secret.data(), (ULONG)secret.size(), (PUCHAR)salt.data(),
        (ULONG)salt.size(), iterations, hash.data(), (ULONG)hash.size(), 0);
    SecureZeroMemory(secret.data(), secret.size());
    BCryptCloseAlgorithmProvider(algorithm, 0);
    return BCRYPT_SUCCESS(status);
}

bool SameBytes(const std::vector<unsigned char> &a, const std::vector<unsigned char> &b)
{
    if (a.size() != b.size())
        return false;
    unsigned char diff = 0;
    for (size_t i = 0; i < a.size(); ++i)
        diff |= (unsigned char)(a[i] ^ b[i]);
    return diff == 0;
}

/// A plain address: one '@', something before it, a dotted domain after it.
bool LooksLikeEmail(const std::wstring &name)
{
    const size_t at = name.find(L'@');
    if (at == std::wstring::npos || at == 0 || name.find(L'@', at + 1) != std::wstring::npos)
        return false;
    const size_t dot = name.find(L'.', at);
    return dot != std::wstring::npos && dot > at + 1 && dot + 1 < name.size() &&
           name.back() != L'.';
}

/// A user name is 3 to 32 of letters, digits, '.', '_' and '-', or an email
/// address of up to 254 characters (which may also use '+' and '@').
bool ValidLocalName(const std::wstring &name)
{
    const bool email = name.find(L'@') != std::wstring::npos;
    if (name.size() < 3 || name.size() > (email ? 254u : 32u))
        return false;
    if (email && !LooksLikeEmail(name))
        return false;
    for (wchar_t c : name)
    {
        const bool ok = (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') ||
                        (c >= L'0' && c <= L'9') || c == L'.' || c == L'_' || c == L'-' ||
                        (email && (c == L'@' || c == L'+'));
        if (!ok)
            return false;
    }
    return true;
}

// ---- Account store ----
//
// One record per line, fields separated by '|' (neither user names nor
// addresses may contain it):
//   local|<name>|<iterations>|<salt hex>|<hash hex>|<created>
//   google|<address>|<first sign-in>|<last sign-in>

struct Record
{
    std::vector<std::string> fields;
};

std::mutex s_storeLock;

bool LoadRecords(std::vector<Record> &records)
{
    records.clear();
    std::ifstream file(AuthStorePath(), std::ios::binary);
    if (!file)
        return true;
    std::string line;
    while (std::getline(file, line))
    {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        if (line.empty() || line[0] == '#')
            continue;
        Record record;
        std::stringstream parts(line);
        std::string field;
        while (std::getline(parts, field, '|'))
            record.fields.push_back(field);
        records.push_back(record);
    }
    return true;
}

bool SaveRecords(const std::vector<Record> &records)
{
    const std::wstring path = AuthStorePath();
    const std::wstring folder = path.substr(0, path.find_last_of(L'\\'));
    CreateDirectoryW(folder.c_str(), nullptr);
    const std::wstring temp = path + L".tmp";
    {
        std::ofstream file(temp, std::ios::binary | std::ios::trunc);
        if (!file)
            return false;
        file << "# KOPACpad accounts. Passwords are stored as PBKDF2-SHA256 hashes only.\n";
        for (const Record &record : records)
        {
            for (size_t i = 0; i < record.fields.size(); ++i)
            {
                if (i)
                    file << '|';
                file << record.fields[i];
            }
            file << '\n';
        }
        if (!file)
            return false;
    }
    // A virus scanner often holds a file it has just seen being written, so the
    // swap is retried briefly. COPY_ALLOWED covers a redirected AppData folder,
    // where Windows reports the two names as being on different devices.
    for (int attempt = 0; attempt < 20; ++attempt)
    {
        if (MoveFileExW(temp.c_str(), path.c_str(),
                        MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED |
                            MOVEFILE_WRITE_THROUGH))
            return true;
        const DWORD error = GetLastError();
        if (error != ERROR_SHARING_VIOLATION && error != ERROR_ACCESS_DENIED &&
            error != ERROR_LOCK_VIOLATION)
            break;
        Sleep(50);
    }
    DeleteFileW(temp.c_str());
    return false;
}

Record *FindRecord(std::vector<Record> &records, const char *kind, const std::wstring &name)
{
    const std::string key = ToUtf8(Lower(name));
    for (Record &record : records)
    {
        if (record.fields.size() >= 2 && record.fields[0] == kind &&
            ToUtf8(Lower(FromUtf8(record.fields[1]))) == key)
            return &record;
    }
    return nullptr;
}
} // namespace

// ---- Messages ----

const wchar_t *AuthStatusMessage(AuthStatus status) noexcept
{
    switch (status)
    {
    case AuthStatus::Ok:
        return L"";
    case AuthStatus::InvalidName:
        return L"Use an email address, or 3 to 32 letters, digits, dots, dashes or "
               L"underscores.";
    case AuthStatus::WeakPassword:
        return L"Use a password of at least 8 characters.";
    case AuthStatus::NameTaken:
        return L"That user name is already taken on this PC.";
    case AuthStatus::UnknownAccount:
        return L"There is no account with that user name. Create one first.";
    case AuthStatus::WrongPassword:
        return L"That password is not right. Try again.";
    case AuthStatus::StorageError:
        return L"The account list could not be saved.";
    }
    return L"";
}

std::wstring AuthStorePath()
{
    PWSTR roaming = nullptr;
    std::wstring path;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &roaming)) && roaming)
        path = roaming;
    CoTaskMemFree(roaming);
    if (path.empty())
        path = L".";
    return path + L"\\KOPACpad\\accounts.txt";
}

std::wstring AuthUtcNow()
{
    SYSTEMTIME now = {};
    GetSystemTime(&now);
    wchar_t buffer[32];
    swprintf_s(buffer, L"%04u-%02u-%02uT%02u:%02u:%02uZ", now.wYear, now.wMonth, now.wDay,
               now.wHour, now.wMinute, now.wSecond);
    return buffer;
}

// ---- Local accounts ----

AuthStatus AuthCreateLocalAccount(const std::wstring &rawName, const std::wstring &password)
{
    const std::wstring name = Trim(rawName);
    if (!ValidLocalName(name))
        return AuthStatus::InvalidName;
    if ((int)password.size() < kMinPasswordLength)
        return AuthStatus::WeakPassword;
    std::lock_guard<std::mutex> lock(s_storeLock);
    std::vector<Record> records;
    LoadRecords(records);
    if (FindRecord(records, "local", name))
        return AuthStatus::NameTaken;
    std::vector<unsigned char> salt(kSaltBytes), hash;
    if (!Random(salt.data(), salt.size()) || !DeriveHash(password, salt, kPbkdf2Iterations, hash))
        return AuthStatus::StorageError;
    Record record;
    record.fields = {"local", ToUtf8(name), std::to_string(kPbkdf2Iterations), Hex(salt), Hex(hash),
                     ToUtf8(AuthUtcNow())};
    records.push_back(record);
    return SaveRecords(records) ? AuthStatus::Ok : AuthStatus::StorageError;
}

AuthStatus AuthSignInLocal(const std::wstring &rawName, const std::wstring &password, Account &out)
{
    const std::wstring name = Trim(rawName);
    std::vector<Record> records;
    {
        std::lock_guard<std::mutex> lock(s_storeLock);
        LoadRecords(records);
    }
    Record *record = FindRecord(records, "local", name);
    if (!record || record->fields.size() < 5)
        return AuthStatus::UnknownAccount;
    const ULONG iterations = (ULONG)strtoul(record->fields[2].c_str(), nullptr, 10);
    const std::vector<unsigned char> salt = Unhex(record->fields[3]);
    const std::vector<unsigned char> stored = Unhex(record->fields[4]);
    std::vector<unsigned char> hash;
    if (iterations == 0 || salt.empty() || stored.empty() ||
        !DeriveHash(password, salt, iterations, hash))
        return AuthStatus::StorageError;
    if (!SameBytes(hash, stored))
        return AuthStatus::WrongPassword;
    out.kind = AccountKind::Local;
    out.name = FromUtf8(record->fields[1]); // the spelling chosen at sign-up
    return AuthStatus::Ok;
}

// ---- Google accounts ----

AuthStatus AuthRecordGoogleAccount(const std::wstring &rawEmail, Account &out)
{
    const std::wstring email = Lower(Trim(rawEmail));
    std::lock_guard<std::mutex> lock(s_storeLock);
    std::vector<Record> records;
    LoadRecords(records);
    const std::string now = ToUtf8(AuthUtcNow());
    if (Record *record = FindRecord(records, "google", email))
    {
        record->fields.resize(4);
        record->fields[3] = now;
    }
    else
    {
        Record fresh;
        fresh.fields = {"google", ToUtf8(email), now, now};
        records.push_back(fresh);
    }
    out.kind = AccountKind::Google;
    out.name = email;
    return SaveRecords(records) ? AuthStatus::Ok : AuthStatus::StorageError;
}
