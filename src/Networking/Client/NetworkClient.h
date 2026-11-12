// ============================================================================
// Dionite — Networking: HTTP client with an injected transport.
//
// The core never opens sockets itself: the iOS host (or a tool) installs a
// transport and the client routes requests through it. With no transport the
// client fails loudly (503) instead of pretending an empty 200 succeeded.
// ============================================================================
#pragma once
#include <string>
#include <functional>
#include <unordered_map>

namespace dionite::net {

struct HttpResponse {
    int statusCode;
    std::string body;
    std::unordered_map<std::string, std::string> headers;
};

class NetworkClient {
public:
    /// Host-supplied HTTP stack (NSURLSession on iOS, libcurl in tools).
    using Transport = std::function<HttpResponse(const std::string& method,
                                                 const std::string& url,
                                                 const std::string& body,
                                                 const std::string& bearer)>;

    explicit NetworkClient(std::string baseUrl, Transport transport = {})
        : baseUrl_(std::move(baseUrl)), transport_(std::move(transport)) {}

    void setTransport(Transport transport) { transport_ = std::move(transport); }
    bool hasTransport() const { return static_cast<bool>(transport_); }
    void setBearerToken(std::string t) { token_ = std::move(t); }

    HttpResponse get(const std::string& path) const { return req("GET", path, ""); }
    HttpResponse post(const std::string& path, const std::string& body) const { return req("POST", path, body); }
    HttpResponse put(const std::string& path, const std::string& body) const { return req("PUT", path, body); }
    HttpResponse del(const std::string& path) const { return req("DELETE", path, ""); }

    const std::string& baseUrl() const { return baseUrl_; }
    const std::string& token()   const { return token_; }

private:
    HttpResponse req(const std::string& method, const std::string& path, const std::string& body) const {
        if (!transport_) {
            return {503, "{\"error\":\"No HTTP transport configured\"}", {}};
        }
        return transport_(method, baseUrl_ + path, body, token_);
    }
    std::string baseUrl_;
    Transport transport_;
    std::string token_;
};

} // namespace dionite::net
