#include "net.hpp"
#include "resource.h"

#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include <openssl/ssl.h>
#include <openssl/err.h>
#include <openssl/x509.h>
#include <openssl/pem.h>
#include <openssl/crypto.h>
#include <openssl/sha.h>

#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace lunacompanion {

namespace {

constexpr int kMaxRedirects = 5;
constexpr DWORD kConnectTimeoutMs = 15000;
constexpr DWORD kIoTimeoutMs = 30000;
constexpr size_t kMaxMemoryBody = 32 * 1024 * 1024;

struct UrlParts {
    std::string scheme;
    std::string host;
    int port;
    std::string path;
};

std::string Utf8FromWide(const std::wstring& wide) {
    if (wide.empty()) return std::string();
    int length = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), (int)wide.size(),
                                     nullptr, 0, nullptr, nullptr);
    if (length <= 0) return std::string();
    std::string result(length, '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), (int)wide.size(),
                        &result[0], length, nullptr, nullptr);
    return result;
}

std::wstring WideFromUtf8(const std::string& utf8) {
    if (utf8.empty()) return std::wstring();
    int length = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), (int)utf8.size(),
                                     nullptr, 0);
    if (length <= 0) return std::wstring();
    std::wstring result(length, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), (int)utf8.size(),
                        &result[0], length);
    return result;
}

std::string LowerAscii(const std::string& value) {
    std::string lower = value;
    for (std::string::size_type i = 0; i < lower.size(); ++i) {
        if (lower[i] >= 'A' && lower[i] <= 'Z')
            lower[i] += 'a' - 'A';
    }
    return lower;
}

std::string Trim(const std::string& value) {
    std::string::size_type begin = 0;
    while (begin < value.size() &&
           (value[begin] == ' ' || value[begin] == '\t')) ++begin;
    std::string::size_type end = value.size();
    while (end > begin &&
           (value[end - 1] == ' ' || value[end - 1] == '\t')) --end;
    return value.substr(begin, end - begin);
}

bool ParseUrl(const std::string& raw, UrlParts& parts) {
    size_t schemePos = raw.find("://");
    if (schemePos == std::string::npos) return false;
    std::string scheme = LowerAscii(raw.substr(0, schemePos));
    if (scheme != "http" && scheme != "https") return false;

    std::string rest = raw.substr(schemePos + 3);
    size_t authorityEnd = rest.find_first_of('/');
    std::string authority = authorityEnd == std::string::npos
                                ? rest
                                : rest.substr(0, authorityEnd);
    std::string path = authorityEnd == std::string::npos
                           ? "/"
                           : rest.substr(authorityEnd);
    if (path.empty()) path = "/";

    std::string host = authority;
    int port = scheme == "https" ? 443 : 80;
    size_t colon = authority.rfind(':');
    if (colon != std::string::npos) {
        size_t bracket = authority.find(']');
        if (bracket == std::string::npos || bracket < colon) {
            host = authority.substr(0, colon);
            std::string portText = authority.substr(colon + 1);
            if (!portText.empty()) port = std::atoi(portText.c_str());
        }
    }
    if (host.empty()) return false;

    parts.scheme = scheme;
    parts.host = host;
    parts.port = port;
    parts.path = path;
    return true;
}

// ---- OpenSSL threading support (required for pre-1.1.0 on Windows) ----

struct OsLockTable {
    CRITICAL_SECTION* sections;
    int count;
    OsLockTable() : sections(nullptr), count(0) {}
    void Create() {
        if (count != 0) return;
        count = CRYPTO_num_locks();
        if (count <= 0) return;
        sections = new CRITICAL_SECTION[count];
        for (int i = 0; i < count; ++i) InitializeCriticalSection(&sections[i]);
    }
    ~OsLockTable() {
        if (!sections) return;
        for (int i = 0; i < count; ++i) DeleteCriticalSection(&sections[i]);
        delete[] sections;
    }
};

OsLockTable g_locks;

void LockingCallback(int mode, int type, const char*, int) {
    if (type < 0 || !g_locks.sections || type >= g_locks.count) return;
    if (mode & CRYPTO_LOCK)
        EnterCriticalSection(&g_locks.sections[type]);
    else
        LeaveCriticalSection(&g_locks.sections[type]);
}

unsigned long ThreadIdCallback() {
    return static_cast<unsigned long>(GetCurrentThreadId());
}

void InitLocks() {
    g_locks.Create();
    CRYPTO_set_id_callback(ThreadIdCallback);
    CRYPTO_set_locking_callback(LockingCallback);
}

SSL_CTX* g_ctx = nullptr;
// 0 = uninitialized, 1 = initializing, 2 = initialized
volatile LONG g_init_state = 0;

bool LoadCaBundle(SSL_CTX* ctx) {
    HMODULE module = GetModuleHandleW(nullptr);
    HRSRC resource = FindResourceW(module, MAKEINTRESOURCEW(IDR_CACERT),
                                   MAKEINTRESOURCEW(10));
    if (!resource) return false;
    HGLOBAL global = LoadResource(module, resource);
    if (!global) return false;
    const char* data = static_cast<const char*>(LockResource(global));
    DWORD size = SizeofResource(module, resource);
    if (!data || size == 0) return false;

    BIO* bio = BIO_new_mem_buf(const_cast<char*>(data), static_cast<int>(size));
    if (!bio) return false;

    X509_STORE* store = SSL_CTX_get_cert_store(ctx);
    X509* cert = nullptr;
    while ((cert = PEM_read_bio_X509(bio, nullptr, nullptr, nullptr)) != nullptr) {
        X509_STORE_add_cert(store, cert);
        X509_free(cert);
    }
    BIO_free(bio);
    ERR_clear_error();
    return true;
}

void CreateContext() {
    g_ctx = SSL_CTX_new(SSLv23_client_method());
    if (!g_ctx) return;
    SSL_CTX_set_options(g_ctx, SSL_OP_NO_SSLv2 | SSL_OP_NO_SSLv3);
    SSL_CTX_set_verify(g_ctx, SSL_VERIFY_PEER, nullptr);
    SSL_CTX_set_verify_depth(g_ctx, 10);
    SSL_CTX_set_cipher_list(g_ctx, "HIGH:!aNULL:!MD5");
    if (!LoadCaBundle(g_ctx)) {
        SSL_CTX_free(g_ctx);
        g_ctx = nullptr;
    }
}

void InitOnce() {
    WSADATA wsaData;
    if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0)
        return;
    InitLocks();
    SSL_library_init();
    SSL_load_error_strings();
    OpenSSL_add_all_algorithms();
    CreateContext();
}

SSL_CTX* Context() {
    if (InterlockedCompareExchange(&g_init_state, 2, 2) == 2)
        return g_ctx;
    if (InterlockedCompareExchange(&g_init_state, 1, 0) == 0) {
        InitOnce();
        InterlockedExchange(&g_init_state, 2);
    } else {
        while (InterlockedCompareExchange(&g_init_state, 2, 2) != 2) {
            Sleep(1);
        }
    }
    return g_ctx;
}

// ---- Socket + TLS transport ----

struct Response {
    int status;
    std::string location;
    long long contentLength;
    bool chunked;
    Response() : status(0), contentLength(-1), chunked(false) {}
};

class BodySink {
public:
    virtual ~BodySink() {}
    virtual bool Begin(const Response&) = 0;
    virtual bool Write(const char* data, size_t size) = 0;
    virtual bool Finish() = 0;
    virtual bool IsCancelled() { return false; }
};

SOCKET ConnectSocket(const UrlParts& parts, BodySink* sink) {
    struct addrinfo hints;
    ZeroMemory(&hints, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;

    char portText[16];
    _snprintf(portText, sizeof(portText), "%d", parts.port);

    struct addrinfo* addresses = nullptr;
    if (getaddrinfo(parts.host.c_str(), portText, &hints, &addresses) != 0)
        return INVALID_SOCKET;

    SOCKET result = INVALID_SOCKET;
    for (struct addrinfo* ai = addresses; ai; ai = ai->ai_next) {
        if (sink && sink->IsCancelled()) break;
        SOCKET socket_ = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (socket_ == INVALID_SOCKET) continue;

        u_long nonBlocking = 1;
        ioctlsocket(socket_, FIONBIO, &nonBlocking);

        int connectResult = connect(socket_, ai->ai_addr, (int)ai->ai_addrlen);
        if (connectResult != 0 && WSAGetLastError() == WSAEWOULDBLOCK) {
            DWORD waited = 0;
            int ready = 0;
            while (waited < kConnectTimeoutMs) {
                if (sink && sink->IsCancelled()) {
                    ready = -1;
                    break;
                }
                fd_set writeSet;
                FD_ZERO(&writeSet);
                FD_SET(socket_, &writeSet);
                TIMEVAL timeout;
                timeout.tv_sec = 0;
                timeout.tv_usec = 250 * 1000;
                ready = select(0, nullptr, &writeSet, nullptr, &timeout);
                if (ready != 0) break;
                waited += 250;
            }
            if (ready == 1) {
                int socketError = 0;
                int socketErrorSize = sizeof(socketError);
                getsockopt(socket_, SOL_SOCKET, SO_ERROR,
                           reinterpret_cast<char*>(&socketError), &socketErrorSize);
                connectResult = socketError == 0 ? 0 : -1;
            } else {
                connectResult = -1;
            }
        }

        u_long blocking = 0;
        ioctlsocket(socket_, FIONBIO, &blocking);

        if (connectResult == 0) {
            result = socket_;
            break;
        }
        closesocket(socket_);
    }
    freeaddrinfo(addresses);
    return result;
}

class MemorySink : public BodySink {
public:
    explicit MemorySink(std::string& storage) : storage_(storage) {}
    bool Begin(const Response&) override { storage_.clear(); return true; }
    bool Write(const char* data, size_t size) override {
        if (storage_.size() + size > kMaxMemoryBody) return false;
        storage_.append(data, size);
        return true;
    }
    bool Finish() override { return true; }
private:
    std::string& storage_;
};

class FileSink : public BodySink {
public:
    FileSink(const std::wstring& path,
             DownloadProgressCallback onProgress,
             void* userData)
        : path_(path),
          handle_(INVALID_HANDLE_VALUE),
          onProgress_(onProgress),
          userData_(userData),
          bytesDownloaded_(0),
          totalBytes_(-1),
          lastNotifyTicks_(0),
          cancelled_(false) {}
    ~FileSink() { Close(); }
    bool Begin(const Response& response) override {
        handle_ = CreateFileW(path_.c_str(), GENERIC_WRITE, 0, nullptr,
                              CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (handle_ == INVALID_HANDLE_VALUE) return false;
        bytesDownloaded_ = 0;
        totalBytes_ = response.contentLength;
        lastNotifyTicks_ = GetTickCount();
        if (!Notify(true)) {
            Close();
            return false;
        }
        return true;
    }
    bool Write(const char* data, size_t size) override {
        if (cancelled_) return false;
        if (size == 0) return true;
        DWORD written = 0;
        if (!WriteFile(handle_, data, (DWORD)size, &written, nullptr) ||
            (size_t)written != size)
            return false;
        bytesDownloaded_ += size;
        return Notify(false);
    }
    bool Finish() override {
        bool ok = !cancelled_ && Notify(true);
        Close();
        return ok;
    }
    bool IsCancelled() override {
        if (cancelled_) return true;
        if (!onProgress_) return false;
        DWORD now = GetTickCount();
        if (now - lastNotifyTicks_ >= 250) {
            return !Notify(true);
        }
        return false;
    }
private:
    bool Notify(bool force) {
        if (cancelled_) return false;
        if (!onProgress_) return true;
        DWORD now = GetTickCount();
        bool done = totalBytes_ >= 0 &&
                    bytesDownloaded_ >= static_cast<unsigned long long>(totalBytes_);
        if (!force && !done && (now - lastNotifyTicks_ < 120))
            return true;
        lastNotifyTicks_ = now;
        DownloadProgress progress{bytesDownloaded_, totalBytes_};
        if (!onProgress_(progress, userData_)) {
            cancelled_ = true;
            return false;
        }
        return true;
    }
    void Close() {
        if (handle_ != INVALID_HANDLE_VALUE) {
            CloseHandle(handle_);
            handle_ = INVALID_HANDLE_VALUE;
        }
    }
    std::wstring path_;
    HANDLE handle_;
    DownloadProgressCallback onProgress_;
    void* userData_;
    unsigned long long bytesDownloaded_;
    long long totalBytes_;
    DWORD lastNotifyTicks_;
    bool cancelled_;
};

struct ByteReader {
    SSL* ssl;
    SOCKET sock;
    BodySink* sink;
    std::vector<char> buffer;
    size_t position;
    bool closed;

    ByteReader(SSL* sslValue, SOCKET socketValue, BodySink* sinkValue)
        : ssl(sslValue), sock(socketValue), sink(sinkValue), position(0), closed(false) {
        buffer.reserve(16384);
    }

    // Returns true when new data was read, false on EOF/error/cancel.
    bool Fill() {
        if (closed) return false;
        if (position == buffer.size()) {
            buffer.clear();
            position = 0;
        } else if (position >= 16384) {
            buffer.erase(buffer.begin(), buffer.begin() + position);
            position = 0;
        }
        char chunk[16384];
        DWORD startTicks = GetTickCount();
        for (;;) {
            if (sink && sink->IsCancelled()) return false;
            int received = SSL_read(ssl, chunk, (int)sizeof(chunk));
            if (received > 0) {
                buffer.insert(buffer.end(), chunk, chunk + received);
                return true;
            }
            int error = SSL_get_error(ssl, received);
            if (error == SSL_ERROR_ZERO_RETURN) {
                closed = true;
                return false;
            }
            if (error == SSL_ERROR_WANT_READ || error == SSL_ERROR_WANT_WRITE) {
                if (GetTickCount() - startTicks >= kIoTimeoutMs)
                    return false;
                fd_set readSet;
                fd_set writeSet;
                FD_ZERO(&readSet);
                FD_ZERO(&writeSet);
                if (error == SSL_ERROR_WANT_READ) FD_SET(sock, &readSet);
                if (error == SSL_ERROR_WANT_WRITE) FD_SET(sock, &writeSet);
                TIMEVAL tv;
                tv.tv_sec = 0;
                tv.tv_usec = 250 * 1000;
                int ready = select(0,
                                   error == SSL_ERROR_WANT_READ ? &readSet : nullptr,
                                   error == SSL_ERROR_WANT_WRITE ? &writeSet : nullptr,
                                   nullptr, &tv);
                if (ready < 0) return false;
                continue;
            }
            return false;
        }
    }

    bool ReadLine(std::string& line) {
        line.clear();
        for (;;) {
            for (size_t i = position; i + 1 < buffer.size(); ++i) {
                if (buffer[i] == '\r' && buffer[i + 1] == '\n') {
                    line.assign(buffer.data() + position, i - position);
                    position = i + 2;
                    return true;
                }
            }
            if (buffer.size() - position > 64 * 1024) return false;
            if (closed) return false;
            if (!Fill()) return false;
        }
    }

    bool ReadExact(size_t count, std::string& output) {
        output.clear();
        while (output.size() < count) {
            if (position < buffer.size()) {
                size_t available = buffer.size() - position;
                size_t take = available < count - output.size()
                                  ? available
                                  : count - output.size();
                output.append(buffer.data() + position, take);
                position += take;
                continue;
            }
            if (closed) return false;
            if (!Fill()) return false;
        }
        return true;
    }

    void Discard() {
        while (!closed) {
            if (position < buffer.size()) position = buffer.size();
            if (!Fill()) return;
        }
    }
};

bool SslWrite(SSL* ssl, const char* data, size_t size) {
    size_t sent = 0;
    while (sent < size) {
        int written = SSL_write(ssl, data + sent, (int)(size - sent));
        if (written > 0) {
            sent += written;
        } else {
            int error = SSL_get_error(ssl, written);
            if (error == SSL_ERROR_WANT_READ || error == SSL_ERROR_WANT_WRITE)
                continue;
            return false;
        }
    }
    return true;
}

bool SslReadBody(ByteReader& reader, const Response& response,
                 BodySink& sink) {
    std::string line;
    if (reader.closed) return true;

    if (response.chunked) {
        while (true) {
            line.clear();
            if (!reader.ReadLine(line)) return false;
            size_t semicolon = line.find(';');
            std::string sizeText = line.substr(0, semicolon);
            unsigned long chunkSize = std::strtoul(sizeText.c_str(), nullptr, 16);
            if (chunkSize == 0) {
                // Trailer section ends with an empty line.
                line.clear();
                while (reader.ReadLine(line)) {
                    if (line.empty()) return true;
                }
                return true;
            }
            std::string chunk;
            if (!reader.ReadExact(chunkSize, chunk)) return false;
            if (!sink.Write(chunk.data(), chunk.size())) return false;
            if (!reader.ReadLine(line)) return false;
        }
    }

    if (response.contentLength >= 0) {
        size_t remaining = (size_t)response.contentLength;
        while (remaining > 0) {
            if (reader.position >= reader.buffer.size()) {
                if (reader.closed) return false;
                if (!reader.Fill()) return false;
                continue;
            }
            size_t available = reader.buffer.size() - reader.position;
            size_t take = available < remaining ? available : remaining;
            if (!sink.Write(reader.buffer.data() + reader.position, take))
                return false;
            reader.position += take;
            remaining -= take;
        }
        return true;
    }

    for (;;) {
        if (reader.position < reader.buffer.size()) {
            size_t available = reader.buffer.size() - reader.position;
            if (!sink.Write(reader.buffer.data() + reader.position, available))
                return false;
            reader.position = reader.buffer.size();
        }
        if (reader.closed) return true;
        if (!reader.Fill()) return reader.closed;
    }
}

bool ReadResponse(ByteReader& reader, Response& response, BodySink& sink,
                  bool& redirect) {
    std::string line;
    if (!reader.ReadLine(line)) return false;
    if (line.compare(0, 5, "HTTP/") != 0) return false;
    size_t space = line.find(' ');
    if (space == std::string::npos) return false;
    response.status = std::atoi(line.c_str() + space + 1);

    while (true) {
        line.clear();
        if (!reader.ReadLine(line)) return false;
        if (line.empty()) break;
        size_t colon = line.find(':');
        if (colon == std::string::npos) continue;
        std::string name = LowerAscii(line.substr(0, colon));
        std::string value = Trim(line.substr(colon + 1));
        if (name == "location") {
            response.location = value;
        } else if (name == "transfer-encoding") {
            if (LowerAscii(value).find("chunked") != std::string::npos)
                response.chunked = true;
        } else if (name == "content-length") {
            response.contentLength = std::atoll(value.c_str());
        }
    }

    redirect = (response.status == 301 || response.status == 302 ||
                response.status == 303 || response.status == 307 ||
                response.status == 308) &&
               !response.location.empty();
    if (redirect) {
        return true;
    }

    if (response.status < 200 || response.status >= 300)
        return false;

    return sink.Begin(response) && SslReadBody(reader, response, sink) && sink.Finish();
}

std::string ResolveRedirect(const std::string& base, const std::string& location) {
    if (location.compare(0, 2, "//") == 0) {
        size_t schemePos = base.find("://");
        if (schemePos == std::string::npos) return std::string();
        return base.substr(0, schemePos) + ":" + location;
    }
    if (location.compare(0, 5, "http:") == 0 ||
        location.compare(0, 6, "https:") == 0)
        return location;
    if (location.empty() || location[0] == '#') return std::string();
    if (location[0] == '/') {
        size_t schemePos = base.find("://");
        if (schemePos == std::string::npos) return std::string();
        size_t authorityBegin = schemePos + 3;
        size_t slash = base.find('/', authorityBegin);
        std::string root = slash == std::string::npos
                               ? base
                               : base.substr(0, slash);
        return root + location;
    }
    size_t slash = base.find_last_of('/');
    if (slash == std::string::npos) return location;
    return base.substr(0, slash + 1) + location;
}

bool RequestOnce(const std::string& url, const std::string& headers,
                 BodySink& sink, std::string& finalUrl, int& status) {
    finalUrl = url;
    SSL_CTX* ctx = Context();
    if (!ctx) return false;

    UrlParts parts;
    if (!ParseUrl(url, parts)) return false;
    if (parts.scheme != "https") return false;

    SOCKET socket_ = ConnectSocket(parts, &sink);
    if (socket_ == INVALID_SOCKET) return false;

    DWORD receiveTimeout = kIoTimeoutMs;
    DWORD sendTimeout = kIoTimeoutMs;
    setsockopt(socket_, SOL_SOCKET, SO_RCVTIMEO,
               reinterpret_cast<const char*>(&receiveTimeout), sizeof(receiveTimeout));
    setsockopt(socket_, SOL_SOCKET, SO_SNDTIMEO,
               reinterpret_cast<const char*>(&sendTimeout), sizeof(sendTimeout));

    SSL* ssl = SSL_new(ctx);
    if (!ssl) {
        closesocket(socket_);
        return false;
    }
    SSL_set_fd(ssl, (int)socket_);

    if (parts.host.find(':') == std::string::npos)
        SSL_set_tlsext_host_name(ssl, parts.host.c_str());
    X509_VERIFY_PARAM* param = SSL_get0_param(ssl);
    X509_VERIFY_PARAM_set1_host(param, parts.host.c_str(), 0);

    if (SSL_connect(ssl) != 1) {
        SSL_free(ssl);
        closesocket(socket_);
        return false;
    }

    std::string request = "GET " + parts.path + " HTTP/1.1\r\n"
                          "Host: " + parts.host;
    if (parts.port != 443)
        request += ":" + std::to_string(parts.port);
    request += "\r\nConnection: keep-alive\r\nAccept: */*\r\n";
    request += headers;
    if (!headers.empty() && headers[headers.size() - 1] != '\n')
        request += "\r\n";
    request += "\r\n";

    if (!SslWrite(ssl, request.data(), request.size())) {
        SSL_free(ssl);
        closesocket(socket_);
        return false;
    }

    u_long nonBlockingRead = 1;
    ioctlsocket(socket_, FIONBIO, &nonBlockingRead);
    ByteReader reader(ssl, socket_, &sink);
    Response response;
    bool redirect = false;
    bool ok = ReadResponse(reader, response, sink, redirect);

    SSL_free(ssl);
    closesocket(socket_);

    if (!ok) return false;
    if (redirect) {
        finalUrl = ResolveRedirect(parts.scheme + "://" + parts.host +
                                   (parts.port != 443
                                        ? (":" + std::to_string(parts.port))
                                        : std::string()) + parts.path,
                                   response.location);
        status = response.status;
        return !finalUrl.empty();
    }
    status = response.status;
    return true;
}

bool HttpsGet(const std::string& requestUrl, const std::string& headers,
              BodySink& sink) {
    std::string url = requestUrl;
    int status = 0;
    for (int redirects = 0; redirects <= kMaxRedirects; ++redirects) {
        std::string finalUrl;
        if (!RequestOnce(url, headers, sink, finalUrl, status))
            return false;
        if (status >= 200 && status < 300) return true;
        if (status != 301 && status != 302 && status != 303 &&
            status != 307 && status != 308)
            return false;
        url = finalUrl;
    }
    return false;
}

} // namespace

std::wstring ToHttps(const std::wstring& url) {
    if (url.compare(0, 2, L"//") == 0)
        return L"https:" + url;
    if (url.size() >= 5 &&
        (url.compare(0, 5, L"http:") == 0 || url.compare(0, 5, L"HTTP:") == 0))
        return L"https" + url.substr(4);
    return url;
}

bool HttpsFetch(const std::wstring& url, const std::wstring& headers,
                std::wstring& out) {
    std::string body;
    MemorySink sink(body);
    std::string normalized = Utf8FromWide(ToHttps(url));
    if (normalized.compare(0, 6, "https:") != 0) return false;
    if (!HttpsGet(normalized, Utf8FromWide(headers), sink)) return false;
    out = WideFromUtf8(body);
    return true;
}

bool HttpsDownload(const std::wstring& url, const std::wstring& path,
                   const std::wstring& headers,
                   DownloadProgressCallback onProgress,
                   void* userData) {
    FileSink sink(path, onProgress, userData);
    std::string normalized = Utf8FromWide(ToHttps(url));
    if (normalized.compare(0, 6, "https:") != 0) return false;
    return HttpsGet(normalized, Utf8FromWide(headers), sink);
}

bool FileSha256Hex(const std::wstring& path, std::wstring& hexOut) {
    hexOut.clear();
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;

    SHA256_CTX ctx;
    if (!SHA256_Init(&ctx)) {
        CloseHandle(file);
        return false;
    }
    unsigned char buf[16384];
    DWORD bytesRead = 0;
    bool ok = true;
    while (ReadFile(file, buf, sizeof(buf), &bytesRead, nullptr)) {
        if (bytesRead == 0) break;
        if (!SHA256_Update(&ctx, buf, bytesRead)) {
            ok = false;
            break;
        }
    }
    CloseHandle(file);
    if (!ok) return false;

    unsigned char digest[SHA256_DIGEST_LENGTH];
    if (!SHA256_Final(digest, &ctx)) return false;

    static const wchar_t kHexDigits[] = L"0123456789abcdef";
    hexOut.reserve(SHA256_DIGEST_LENGTH * 2);
    for (int i = 0; i < SHA256_DIGEST_LENGTH; ++i) {
        hexOut.push_back(kHexDigits[(digest[i] >> 4) & 0xF]);
        hexOut.push_back(kHexDigits[digest[i] & 0xF]);
    }
    return true;
}

} // namespace lunacompanion