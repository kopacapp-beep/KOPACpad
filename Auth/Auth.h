#pragma once

#include <windows.h>

#include <string>

// ---- Accounts ----

/// How a person signed in. A local account is a user name and password kept on
/// this PC; a Google account is an address Google confirmed through OAuth.
enum class AccountKind
{
    Local,
    Google
};

/// The signed-in identity. `name` is the local user name or the Google address;
/// it is what KOPACpad writes into a document as its author.
struct Account
{
    AccountKind kind = AccountKind::Local;
    std::wstring name;
};

enum class AuthStatus
{
    Ok,
    InvalidName,      // neither an email address nor 3..32 letters, digits, '.', '_', '-'
    WeakPassword,     // password shorter than kMinPasswordLength
    NameTaken,
    UnknownAccount,
    WrongPassword,
    StorageError
};

constexpr int kMinPasswordLength = 8;

/// A sentence for the sign-in dialogs, e.g. "That password is not right."
const wchar_t *AuthStatusMessage(AuthStatus status) noexcept;

/// Accounts live in %APPDATA%\KOPACpad\accounts.txt. Passwords are stored only
/// as PBKDF2-HMAC-SHA256 hashes with a random per-account salt.
std::wstring AuthStorePath();

AuthStatus AuthCreateLocalAccount(const std::wstring &name, const std::wstring &password);
AuthStatus AuthSignInLocal(const std::wstring &name, const std::wstring &password, Account &out);

// ---- Google accounts ----

/// Records an address Google has verified (first and latest sign-in) and fills
/// `out`. The sign-in stands even if the record cannot be written.
AuthStatus AuthRecordGoogleAccount(const std::wstring &email, Account &out);

// ---- Time ----

/// Current UTC time as ISO 8601, e.g. "2026-11-21T15:02:11Z".
std::wstring AuthUtcNow();
