// OAuth/OAuth.cpp
#include "pch.h"

#include "OAuth.h"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <bcrypt.h>
#include <shellapi.h>
#include <wincred.h>
#include <winhttp.h>

#include <cstring>
#include <cwctype>
#include <string>
#include <vector>

// ---- Text helpers ----

namespace
{
constexpr wchar_t kAuthorizeUrl[] = L"https://accounts.google.com/o/oauth2/v2/auth";
constexpr wchar_t kTokenHost[] = L"oauth2.googleapis.com";
constexpr wchar_t kTokenPath[] = L"/token";
constexpr ULONGLONG kTimeoutMs = 5 * 60 * 1000;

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

std::wstring Trim(const std::wstring &text)
{
    size_t a = 0, b = text.size();
    while (a < b && iswspace(text[a]))
        ++a;
    while (b > a && iswspace(text[b - 1]))
        --b;
    return text.substr(a, b - a);
}

std::string Base64Url(const unsigned char *bytes, size_t size)
{
    static const char table[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    std::string out;
    size_t i = 0;
    for (; i + 2 < size; i += 3)
    {
        const unsigned v = (bytes[i] << 16) | (bytes[i + 1] << 8) | bytes[i + 2];
        out += table[(v >> 18) & 63];
        out += table[(v >> 12) & 63];
        out += table[(v >> 6) & 63];
        out += table[v & 63];
    }
    if (i < size)
    {
        unsigned v = bytes[i] << 16;
        if (i + 1 < size)
            v |= bytes[i + 1] << 8;
        out += table[(v >> 18) & 63];
        out += table[(v >> 12) & 63];
        if (i + 1 < size)
            out += table[(v >> 6) & 63];
    }
    return out; // RFC 7636 and JWTs use base64url without padding
}

std::string Base64UrlDecode(const std::string &text)
{
    auto value = [](char c) -> int
    {
        if (c >= 'A' && c <= 'Z')
            return c - 'A';
        if (c >= 'a' && c <= 'z')
            return c - 'a' + 26;
        if (c >= '0' && c <= '9')
            return c - '0' + 52;
        if (c == '-' || c == '+')
            return 62;
        if (c == '_' || c == '/')
            return 63;
        return -1;
    };
    std::string out;
    unsigned buffer = 0;
    int bits = 0;
    for (char c : text)
    {
        const int v = value(c);
        if (v < 0)
            continue;
        buffer = (buffer << 6) | (unsigned)v;
        bits += 6;
        if (bits >= 8)
        {
            bits -= 8;
            out += (char)((buffer >> bits) & 0xFF);
        }
    }
    return out;
}

std::string UrlEncode(const std::string &text)
{
    static const char hex[] = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : text)
    {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
            c == '-' || c == '_' || c == '.' || c == '~')
            out += (char)c;
        else
        {
            out += '%';
            out += hex[c >> 4];
            out += hex[c & 15];
        }
    }
    return out;
}

std::string UrlDecode(const std::string &text)
{
    std::string out;
    for (size_t i = 0; i < text.size(); ++i)
    {
        if (text[i] == '+')
            out += ' ';
        else if (text[i] == '%' && i + 2 < text.size())
        {
            out += (char)strtol(text.substr(i + 1, 2).c_str(), nullptr, 16);
            i += 2;
        }
        else
            out += text[i];
    }
    return out;
}

/// Value of `name` in a query string such as "state=a&code=b".
std::string QueryValue(const std::string &query, const std::string &name)
{
    size_t start = 0;
    while (start <= query.size())
    {
        size_t end = query.find('&', start);
        if (end == std::string::npos)
            end = query.size();
        const std::string pair = query.substr(start, end - start);
        const size_t eq = pair.find('=');
        if (eq != std::string::npos && pair.substr(0, eq) == name)
            return UrlDecode(pair.substr(eq + 1));
        start = end + 1;
    }
    return {};
}

/// String value of a top-level key in a flat JSON object. Enough for Google's
/// token response and ID-token claims, which are flat and ASCII-escaped.
std::string JsonString(const std::string &json, const std::string &key)
{
    const std::string quoted = "\"" + key + "\"";
    size_t at = json.find(quoted);
    if (at == std::string::npos)
        return {};
    at = json.find(':', at + quoted.size());
    if (at == std::string::npos)
        return {};
    at = json.find_first_not_of(" \t\r\n", at + 1);
    if (at == std::string::npos)
        return {};
    if (json[at] != '"')
    {
        const size_t end = json.find_first_of(",}\r\n", at);
        return json.substr(at, end == std::string::npos ? std::string::npos : end - at);
    }
    std::string out;
    for (size_t i = at + 1; i < json.size(); ++i)
    {
        const char c = json[i];
        if (c == '"')
            return out;
        if (c == '\\' && i + 1 < json.size())
        {
            const char e = json[++i];
            if (e == 'u' && i + 4 < json.size())
            {
                const unsigned code = (unsigned)strtoul(json.substr(i + 1, 4).c_str(), nullptr, 16);
                out += ToUtf8(std::wstring(1, (wchar_t)code));
                i += 4;
            }
            else if (e == 'n')
                out += '\n';
            else if (e == 't')
                out += '\t';
            else
                out += e;
        }
        else
            out += c;
    }
    return out;
}

bool Random(void *buffer, size_t size)
{
    return BCRYPT_SUCCESS(BCryptGenRandom(nullptr, (PUCHAR)buffer, (ULONG)size,
                                          BCRYPT_USE_SYSTEM_PREFERRED_RNG));
}

bool Sha256(const std::string &data, unsigned char digest[32])
{
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    if (!BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0)))
        return false;
    const NTSTATUS status = BCryptHash(algorithm, nullptr, 0, (PUCHAR)data.data(),
                                       (ULONG)data.size(), digest, 32);
    BCryptCloseAlgorithmProvider(algorithm, 0);
    return BCRYPT_SUCCESS(status);
}

std::string RandomToken(size_t bytes)
{
    std::vector<unsigned char> buffer(bytes);
    if (!Random(buffer.data(), buffer.size()))
        return {};
    return Base64Url(buffer.data(), buffer.size());
}

struct Client
{
    std::wstring id;
    std::wstring secret;
};

bool LoadClient(Client &client)
{
    PCREDENTIALW credential = nullptr;
    if (!CredReadW(kGoogleCredentialTarget, CRED_TYPE_GENERIC, 0, &credential) || !credential)
        return false;
    if (credential->UserName)
        client.id = credential->UserName;
    if (credential->CredentialBlob && credential->CredentialBlobSize >= sizeof(wchar_t))
        client.secret.assign((const wchar_t *)credential->CredentialBlob,
                             credential->CredentialBlobSize / sizeof(wchar_t));
    CredFree(credential);
    return !client.id.empty();
}

// ---- Winsock lifetime ----

class WinsockSession
{
public:
    WinsockSession() { m_ok = WSAStartup(MAKEWORD(2, 2), &m_data) == 0; }
    ~WinsockSession()
    {
        if (m_ok)
            WSACleanup();
    }
    WinsockSession(const WinsockSession &) = delete;
    WinsockSession &operator=(const WinsockSession &) = delete;
    bool Ok() const { return m_ok; }

private:
    WSADATA m_data = {};
    bool m_ok = false;
};

/// Owns a socket; closes it on destruction.
class SocketHandle
{
public:
    explicit SocketHandle(SOCKET s = INVALID_SOCKET) : m_socket(s) {}
    ~SocketHandle() { Reset(); }
    SocketHandle(const SocketHandle &) = delete;
    SocketHandle &operator=(const SocketHandle &) = delete;
    SOCKET Get() const { return m_socket; }
    void Reset(SOCKET s = INVALID_SOCKET)
    {
        if (m_socket != INVALID_SOCKET)
            closesocket(m_socket);
        m_socket = s;
    }

private:
    SOCKET m_socket;
};

// ---- Loopback redirect ----

const char kPageTemplate[] =
    "<!doctype html><html><head><meta charset=\"utf-8\"><title>KOPACpad</title>"
    "<style>body{font-family:Segoe UI,sans-serif;background:#0b0d10;color:#eef0f3;"
    "display:flex;align-items:center;justify-content:center;height:100vh;margin:0}"
    "div{text-align:center}h1{color:#38bdf8;font-size:22px;font-weight:600}"
    "p{color:#aab0b8}</style></head><body><div><h1>%TITLE%</h1><p>%TEXT%</p></div></body></html>";

void Reply(SOCKET client, const std::string &title, const std::string &text)
{
    std::string page = kPageTemplate;
    page.replace(page.find("%TITLE%"), 7, title);
    page.replace(page.find("%TEXT%"), 6, text);
    const std::string response = "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\n"
                                 "Cache-Control: no-store\r\nConnection: close\r\n"
                                 "Content-Length: " +
                                 std::to_string(page.size()) + "\r\n\r\n" + page;
    send(client, response.data(), (int)response.size(), 0);
}

/// Waits for the browser to come back to the listener and returns the query
/// string of the redirect, or false on timeout, cancel or a broken request.
bool AwaitRedirect(SOCKET listener, std::string &query, SOCKET &answered, volatile LONG *cancel,
                   std::wstring &error)
{
    const ULONGLONG deadline = GetTickCount64() + kTimeoutMs;
    for (;;)
    {
        if (cancel && InterlockedCompareExchange(cancel, 0, 0))
        {
            error = L"Sign-in was cancelled.";
            return false;
        }
        if (GetTickCount64() > deadline)
        {
            error = L"Google sign-in timed out. Try again.";
            return false;
        }
        fd_set ready;
        FD_ZERO(&ready);
        FD_SET(listener, &ready);
        timeval wait = {0, 250000};
        if (select(0, &ready, nullptr, nullptr, &wait) <= 0)
            continue;
        SOCKET client = accept(listener, nullptr, nullptr);
        if (client == INVALID_SOCKET)
            continue;
        const DWORD timeoutMs = 5000;
        setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, (const char *)&timeoutMs, sizeof(timeoutMs));
        std::string request;
        char buffer[4096];
        while (request.find("\r\n\r\n") == std::string::npos && request.size() < 16384)
        {
            const int got = recv(client, buffer, sizeof(buffer), 0);
            if (got <= 0)
                break;
            request.append(buffer, (size_t)got);
        }
        // Browsers also ask for /favicon.ico; only the redirect to "/" counts.
        if (request.compare(0, 6, "GET /?") != 0)
        {
            const std::string notFound =
                "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
            send(client, notFound.data(), (int)notFound.size(), 0);
            closesocket(client);
            continue;
        }
        const size_t end = request.find(' ', 6);
        query = request.substr(6, end == std::string::npos ? std::string::npos : end - 6);
        answered = client;
        return true;
    }
}

// ---- Token exchange ----

bool PostForm(const std::string &body, DWORD &status, std::string &response, std::wstring &error)
{
    HINTERNET session = WinHttpOpen(L"KOPACpad", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                     WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session)
        session = WinHttpOpen(L"KOPACpad", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                              WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session)
    {
        error = L"Windows could not start an HTTPS session.";
        return false;
    }
    bool ok = false;
    HINTERNET connection = WinHttpConnect(session, kTokenHost, INTERNET_DEFAULT_HTTPS_PORT, 0);
    HINTERNET request = connection ? WinHttpOpenRequest(connection, L"POST", kTokenPath, nullptr,
                                                        WINHTTP_NO_REFERER,
                                                        WINHTTP_DEFAULT_ACCEPT_TYPES,
                                                        WINHTTP_FLAG_SECURE)
                                   : nullptr;
    if (request)
    {
        static const wchar_t headers[] = L"Content-Type: application/x-www-form-urlencoded\r\n";
        if (WinHttpSendRequest(request, headers, (DWORD)-1L, (LPVOID)body.data(),
                               (DWORD)body.size(), (DWORD)body.size(), 0) &&
            WinHttpReceiveResponse(request, nullptr))
        {
            DWORD size = sizeof(status);
            WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                WINHTTP_HEADER_NAME_BY_INDEX, &status, &size,
                                WINHTTP_NO_HEADER_INDEX);
            for (;;)
            {
                DWORD available = 0;
                if (!WinHttpQueryDataAvailable(request, &available) || available == 0)
                    break;
                std::string chunk(available, '\0');
                DWORD read = 0;
                if (!WinHttpReadData(request, chunk.data(), available, &read) || read == 0)
                    break;
                response.append(chunk.data(), read);
            }
            ok = true;
        }
        else
            error = L"Could not reach Google to finish signing in. Check the internet connection.";
        WinHttpCloseHandle(request);
    }
    else
        error = L"Could not reach Google to finish signing in.";
    if (connection)
        WinHttpCloseHandle(connection);
    WinHttpCloseHandle(session);
    return ok;
}
} // namespace

// ---- Client registration ----

bool GoogleClientConfigured() noexcept
{
    PCREDENTIALW credential = nullptr;
    if (!CredReadW(kGoogleCredentialTarget, CRED_TYPE_GENERIC, 0, &credential) || !credential)
        return false;
    const bool ok = credential->UserName && credential->UserName[0];
    CredFree(credential);
    return ok;
}

std::wstring GoogleClientId()
{
    Client client;
    LoadClient(client);
    SecureZeroMemory(client.secret.data(), client.secret.size() * sizeof(wchar_t));
    return client.id;
}

bool GoogleSaveClient(const std::wstring &rawId, const std::wstring &rawSecret)
{
    const std::wstring id = Trim(rawId);
    std::wstring secret = Trim(rawSecret);
    if (id.empty() || id.find(L".apps.googleusercontent.com") == std::wstring::npos ||
        id == kGoogleClientIdPlaceholder || id.rfind(L"YOUR_", 0) == 0 || secret.empty() ||
        secret.rfind(L"YOUR_", 0) == 0)
    {
        // Google's token endpoint rejects Desktop app exchanges without the
        // secret, so a client is only stored together with one.
        SecureZeroMemory(secret.data(), secret.size() * sizeof(wchar_t));
        return false;
    }
    CREDENTIALW credential = {};
    credential.Type = CRED_TYPE_GENERIC;
    credential.TargetName = const_cast<LPWSTR>(kGoogleCredentialTarget);
    credential.UserName = const_cast<LPWSTR>(id.c_str());
    credential.CredentialBlob = (LPBYTE)secret.data();
    credential.CredentialBlobSize = (DWORD)(secret.size() * sizeof(wchar_t));
    credential.Persist = CRED_PERSIST_LOCAL_MACHINE;
    const bool ok = CredWriteW(&credential, 0) != FALSE;
    SecureZeroMemory(secret.data(), secret.size() * sizeof(wchar_t));
    return ok;
}

// ---- Sign-in ----

bool GoogleSignIn(GoogleIdentity &identity, std::wstring &error, volatile LONG *cancel)
{
    Client client;
    if (!LoadClient(client))
    {
        error = L"Google sign-in is not set up on this PC yet. Choose Google setup.";
        return false;
    }
    if (client.secret.empty())
    {
        // Saved by an earlier version that allowed it; Google would refuse the
        // exchange after the browser round trip, so say so up front.
        error = L"Google setup is missing the client secret. Choose Google setup and paste it.";
        return false;
    }
    WinsockSession winsock;
    if (!winsock.Ok())
    {
        error = L"Windows networking is not available.";
        return false;
    }

    // One-shot listener on a free loopback port. Google accepts any port for
    // http://127.0.0.1 redirects of Desktop app clients.
    SocketHandle listener(socket(AF_INET, SOCK_STREAM, IPPROTO_TCP));
    sockaddr_in address = {};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = 0;
    int length = sizeof(address);
    if (listener.Get() == INVALID_SOCKET ||
        bind(listener.Get(), (sockaddr *)&address, sizeof(address)) != 0 ||
        listen(listener.Get(), 4) != 0 ||
        getsockname(listener.Get(), (sockaddr *)&address, &length) != 0)
    {
        error = L"KOPACpad could not open a local port to receive Google's answer.";
        return false;
    }
    const std::string redirect = "http://127.0.0.1:" + std::to_string(ntohs(address.sin_port));

    const std::string verifier = RandomToken(48);
    const std::string state = RandomToken(24);
    unsigned char digest[32];
    if (verifier.empty() || state.empty() || !Sha256(verifier, digest))
    {
        error = L"Windows could not generate the sign-in keys.";
        return false;
    }
    const std::string challenge = Base64Url(digest, sizeof(digest));
    const std::string url = ToUtf8(kAuthorizeUrl) + "?client_id=" + UrlEncode(ToUtf8(client.id)) +
                            "&redirect_uri=" + UrlEncode(redirect) +
                            "&response_type=code&scope=" + UrlEncode("openid email profile") +
                            "&code_challenge=" + challenge +
                            "&code_challenge_method=S256&state=" + state +
                            "&prompt=select_account";
    if ((INT_PTR)ShellExecuteW(nullptr, L"open", FromUtf8(url).c_str(), nullptr, nullptr,
                               SW_SHOWNORMAL) <= 32)
    {
        error = L"Windows could not open the web browser for Google sign-in.";
        return false;
    }

    std::string query;
    SOCKET answered = INVALID_SOCKET;
    if (!AwaitRedirect(listener.Get(), query, answered, cancel, error))
        return false;
    SocketHandle browser(answered);

    if (QueryValue(query, "state") != state)
    {
        Reply(browser.Get(), "Sign-in not completed", "This answer did not match the request. "
                                                     "Return to KOPACpad and try again.");
        error = L"Google's answer did not match this sign-in. Try again.";
        return false;
    }
    const std::string denied = QueryValue(query, "error");
    const std::string code = QueryValue(query, "code");
    if (!denied.empty() || code.empty())
    {
        Reply(browser.Get(), "Sign-in cancelled", "You can close this tab and return to KOPACpad.");
        error = denied == "access_denied" ? L"Google sign-in was cancelled in the browser."
                                          : L"Google did not complete the sign-in (" +
                                                FromUtf8(denied) + L").";
        return false;
    }

    std::string body = "code=" + UrlEncode(code) + "&client_id=" + UrlEncode(ToUtf8(client.id)) +
                       "&code_verifier=" + verifier + "&redirect_uri=" + UrlEncode(redirect) +
                       "&grant_type=authorization_code";
    if (!client.secret.empty())
        body += "&client_secret=" + UrlEncode(ToUtf8(client.secret));
    SecureZeroMemory(client.secret.data(), client.secret.size() * sizeof(wchar_t));
    DWORD status = 0;
    std::string response;
    const bool posted = PostForm(body, status, response, error);
    SecureZeroMemory(body.data(), body.size());
    if (!posted)
    {
        Reply(browser.Get(), "Sign-in not completed", "Return to KOPACpad for details.");
        return false;
    }
    const std::string idToken = JsonString(response, "id_token");
    if (status != 200 || idToken.empty())
    {
        Reply(browser.Get(), "Sign-in not completed", "Return to KOPACpad for details.");
        const std::string reason = JsonString(response, "error_description").empty()
                                       ? JsonString(response, "error")
                                       : JsonString(response, "error_description");
        error = L"Google refused the sign-in: " +
                (reason.empty() ? std::wstring(L"HTTP ") + std::to_wstring(status)
                                : FromUtf8(reason)) +
                L". Check the client ID and secret in Google setup.";
        return false;
    }

    // The ID token came straight from Google's token endpoint over a verified
    // TLS connection, so its claims are read without checking the signature
    // (OpenID Connect Core 3.1.3.7). Audience and issuer are still checked.
    const size_t first = idToken.find('.');
    const size_t second = idToken.find('.', first + 1);
    const std::string claims =
        (first != std::string::npos && second != std::string::npos)
            ? Base64UrlDecode(idToken.substr(first + 1, second - first - 1))
            : std::string();
    const std::string issuer = JsonString(claims, "iss");
    const std::string audience = JsonString(claims, "aud");
    const std::string email = JsonString(claims, "email");
    const std::string verified = JsonString(claims, "email_verified");
    if ((issuer != "https://accounts.google.com" && issuer != "accounts.google.com") ||
        audience != ToUtf8(client.id) || email.empty() || verified != "true")
    {
        Reply(browser.Get(), "Sign-in not completed", "Return to KOPACpad for details.");
        error = L"Google's answer did not include a verified email address.";
        return false;
    }
    Reply(browser.Get(), "Signed in to KOPACpad",
          "You can close this tab and return to KOPACpad.");
    identity.email = FromUtf8(email);
    identity.name = FromUtf8(JsonString(claims, "name"));
    return true;
}
