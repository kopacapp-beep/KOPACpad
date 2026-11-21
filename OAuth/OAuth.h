#pragma once

#include <windows.h>

#include <string>

// ---- Client registration ----

/// Credential Manager target holding the Google OAuth client: the user name is
/// the client ID and the secret is the client secret Google issues for a
/// "Desktop app" client. Nothing about the client is compiled into the program.
constexpr wchar_t kGoogleCredentialTarget[] = L"KOPACpad/GoogleOAuth";

/// Placeholder shown in the empty Client ID box of Google setup. It is a hint,
/// never a value: GoogleSaveClient refuses it. Replace it by pasting your own
/// "Desktop app" client ID (Google Cloud console > APIs & Services >
/// Credentials > Create credentials > OAuth client ID > Desktop app).
constexpr wchar_t kGoogleClientIdPlaceholder[] = L"YOUR_GOOGLE_CLIENT_ID.apps.googleusercontent.com";

/// True when a client ID is stored for this Windows user.
bool GoogleClientConfigured() noexcept;

/// The stored client ID, or an empty string.
std::wstring GoogleClientId();

/// Stores the client, replacing any earlier one. Surrounding spaces are trimmed.
bool GoogleSaveClient(const std::wstring &clientId, const std::wstring &clientSecret);

// ---- Sign-in ----

struct GoogleIdentity
{
    std::wstring email; // verified Google account address
    std::wstring name;  // display name, may be empty
};

/// Runs Google's installed-app sign-in: opens the system browser on Google's
/// account chooser, receives the answer on a one-shot listener at
/// http://127.0.0.1:<free port>, and redeems the code at Google's token endpoint
/// over HTTPS with PKCE (RFC 7636). Blocks until the browser answers, `cancel`
/// becomes nonzero, or five minutes pass, so call it from a worker thread.
/// On failure `error` holds a sentence fit to show the user.
bool GoogleSignIn(GoogleIdentity &identity, std::wstring &error, volatile LONG *cancel);
///
/// Trust: the ID token comes straight from Google's token endpoint over
/// verified TLS, so the app may read its claims without checking the signature
/// (OpenID Connect Core 3.1.3.7); issuer, audience and email_verified are still
/// checked. Any server KOPACpad might send the token to later must NOT rely on
/// that: a backend has to verify the token's signature against Google's public
/// keys (and its iss, aud and exp) before it trusts the identity.
