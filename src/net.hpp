#pragma once

#include <string>

namespace lunacompanion {

// Switches a http:// URL to https:// and resolves protocol-relative
// ("//host/path") URLs. Anything else is returned unchanged.
std::wstring ToHttps(const std::wstring& url);

// Performs a GET request over TLS (OpenSSL 1.0.2, Mozilla CA bundle
// embedded in the executable via the IDR_CACERT resource). Peer
// certificates are validated against the bundled CAs and the hostname.
// Follows up to 5 HTTP redirects. Body is decoded from UTF-8 into |out|.
// Returns false on transport/verification errors or non-2xx status.
bool HttpsFetch(const std::wstring& url,
                const std::wstring& headers,
                std::wstring& out);

struct DownloadProgress {
    unsigned long long bytesDownloaded;
    long long totalBytes; // -1 when server does not report Content-Length
};

// Return false from the callback to cancel the download immediately.
typedef bool (*DownloadProgressCallback)(const DownloadProgress& progress,
                                         void* userData);

// Same as HttpsFetch, but writes the raw response body to |path|.
bool HttpsDownload(const std::wstring& url,
                   const std::wstring& path,
                   const std::wstring& headers,
                   DownloadProgressCallback onProgress = nullptr,
                   void* userData = nullptr);

// Computes lowercase hex SHA-256 digest of file at |path| using bundled OpenSSL.
bool FileSha256Hex(const std::wstring& path, std::wstring& hexOut);

} // namespace lunacompanion