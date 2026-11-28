#pragma once

#include <windows.h>

#include <string>
#include <vector>

// ---- Accounts ----

/// How a person signed in. A local account is a user name and password kept on
/// this PC; a Google or Microsoft account is an address the provider confirmed
/// through OAuth.
enum class AccountKind
{
    Local,
    Google,
    Microsoft
};

/// The signed-in identity. `name` is the local user name or the provider
/// address; it is what KOPACpad writes into a document as its author.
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
/// as PBKDF2-HMAC-SHA256 hashes with a random per-account salt. Remembered
/// accounts keep their sign-in name in %APPDATA%\KOPACpad\remembered.txt and
/// their password in Windows Credential Manager.
std::wstring AuthStorePath();

AuthStatus AuthCreateLocalAccount(const std::wstring &name, const std::wstring &password);
AuthStatus AuthSignInLocal(const std::wstring &name, const std::wstring &password, Account &out);

// ---- Remembered accounts ----

/// A local account kept on this PC for quick sign-in after "Remember me on this
/// PC" was checked. The password lives in Windows Credential Manager, encrypted
/// for the Windows account; it is never written to the account file.
struct RememberedAccount
{
    std::wstring name;
    bool hasPassword = false;
};

/// Remembered accounts, most recently used first (at most eight).
std::vector<RememberedAccount> AuthRememberedAccounts();

/// Remembers a local account after a successful sign-in: stores the password in
/// Windows Credential Manager and moves the name to the front of the list.
AuthStatus AuthRememberLocalAccount(const std::wstring &name, const std::wstring &password);

/// The password saved for a remembered account; false when none is stored.
bool AuthSavedPassword(const std::wstring &name, std::wstring &outPassword);

/// Forgets the account: deletes the saved password and drops the name.
void AuthForgetAccount(const std::wstring &name);

// ---- Provider accounts ----

/// Records an address Google has verified (first and latest sign-in) and fills
/// `out`. The sign-in stands even if the record cannot be written.
AuthStatus AuthRecordGoogleAccount(const std::wstring &email, Account &out);

/// The same for a personal Microsoft account, kept as its own record kind.
AuthStatus AuthRecordMicrosoftAccount(const std::wstring &email, Account &out);

// ---- Time ----

/// Current UTC time as ISO 8601, e.g. "2026-11-21T15:02:11Z".
std::wstring AuthUtcNow();
