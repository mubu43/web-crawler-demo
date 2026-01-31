#ifndef HTTP_CLIENT_HPP
#define HTTP_CLIENT_HPP

/**
 * @file http_client.hpp
 * @brief HTTP client using libcurl with RAII resource management
 * 
 * This module provides HTTP fetching capabilities using libcurl.
 * It demonstrates RAII patterns for managing curl handles and
 * ensures proper cleanup even when exceptions occur.
 * 
 * DESIGN DECISIONS:
 * - RAII wrapper for CURL handles (CurlHandle class)
 * - Configurable timeouts and retry logic
 * - Automatic redirect following
 * - Content-Type filtering to avoid downloading large binary files
 * - Thread-safe: each HttpClient instance owns its CURL handle
 */

#include "common.hpp"
#include <string>
#include <memory>
#include <functional>

// Forward declare CURL type to avoid including curl headers everywhere
typedef void CURL;

namespace crawler {

/**
 * @class CurlHandle
 * @brief RAII wrapper for CURL easy handle
 * 
 * This class manages a CURL easy handle using RAII principles.
 * The handle is automatically cleaned up when the object is destroyed,
 * preventing resource leaks even if exceptions occur.
 * 
 * Key RAII Benefits:
 * - Automatic cleanup on destruction
 * - Exception-safe resource management  
 * - Clear ownership semantics
 */
class CurlHandle {
public:
    /**
     * @brief Construct and initialize a CURL handle
     * @throws std::runtime_error if curl_easy_init fails
     */
    CurlHandle();
    
    /**
     * @brief Destructor - cleans up CURL handle
     */
    ~CurlHandle();
    
    // Non-copyable (CURL handles cannot be copied)
    CurlHandle(const CurlHandle&) = delete;
    CurlHandle& operator=(const CurlHandle&) = delete;
    
    // Movable
    CurlHandle(CurlHandle&& other) noexcept;
    CurlHandle& operator=(CurlHandle&& other) noexcept;
    
    /**
     * @brief Get the raw CURL pointer
     */
    CURL* get() const { return handle_; }
    
    /**
     * @brief Check if handle is valid
     */
    explicit operator bool() const { return handle_ != nullptr; }
    
    /**
     * @brief Reset handle for reuse
     */
    void reset();

private:
    CURL* handle_;
};

/**
 * @struct HttpResponse
 * @brief Response from an HTTP request
 */
struct HttpResponse {
    int status_code = 0;           ///< HTTP status code
    std::string body;               ///< Response body
    std::string content_type;       ///< Content-Type header
    std::string effective_url;      ///< Final URL after redirects
    size_t content_length = 0;      ///< Content-Length or actual size
    bool success = false;           ///< Request completed successfully
    std::string error;              ///< Error message if failed
};

/**
 * @class HttpClient
 * @brief HTTP client for fetching web pages
 * 
 * Provides methods to fetch web pages using HTTP/HTTPS.
 * Uses libcurl internally with RAII handle management.
 * 
 * Thread Safety: NOT thread-safe. Each thread should have its own
 * HttpClient instance. The CurlHandle is owned by the client.
 * 
 * Example usage:
 * @code
 * HttpClient client;
 * client.set_timeout(30);
 * client.set_user_agent("MyBot/1.0");
 * 
 * auto response = client.get("https://example.com");
 * if (response.success) {
 *     std::cout << response.body << std::endl;
 * }
 * @endcode
 */
class HttpClient {
public:
    /**
     * @brief Construct an HTTP client with default settings
     */
    HttpClient();
    
    /**
     * @brief Destructor
     */
    ~HttpClient();
    
    // Non-copyable due to CURL handle
    HttpClient(const HttpClient&) = delete;
    HttpClient& operator=(const HttpClient&) = delete;
    
    // Movable
    HttpClient(HttpClient&&) noexcept;
    HttpClient& operator=(HttpClient&&) noexcept;
    
    /**
     * @brief Perform an HTTP GET request
     * @param url The URL to fetch
     * @return HttpResponse with the result
     */
    HttpResponse get(const std::string& url);
    
    /**
     * @brief Perform an HTTP HEAD request
     * @param url The URL to check
     * @return HttpResponse with headers only
     */
    HttpResponse head(const std::string& url);
    
    /**
     * @brief Set the connection timeout
     * @param seconds Timeout in seconds
     */
    void set_connection_timeout(long seconds);
    
    /**
     * @brief Set the total request timeout
     * @param seconds Timeout in seconds
     */
    void set_timeout(long seconds);
    
    /**
     * @brief Set the User-Agent header
     * @param user_agent User agent string
     */
    void set_user_agent(const std::string& user_agent);
    
    /**
     * @brief Enable or disable following redirects
     * @param follow Whether to follow redirects
     * @param max_redirects Maximum number of redirects (default 10)
     */
    void set_follow_redirects(bool follow, long max_redirects = 10);
    
    /**
     * @brief Set maximum response body size
     * @param bytes Maximum size in bytes
     */
    void set_max_body_size(size_t bytes);
    
    /**
     * @brief Set accepted content types
     * @param accept Accept header value
     */
    void set_accept(const std::string& accept);

private:
    /**
     * @brief Configure CURL handle with common options
     */
    void configure_common_options();
    
    /**
     * @brief Perform the request with current configuration
     */
    HttpResponse perform_request(const std::string& url, bool head_only);
    
    CurlHandle handle_;              ///< RAII CURL handle
    long connection_timeout_ = 30;   ///< Connection timeout
    long timeout_ = 60;              ///< Total timeout
    std::string user_agent_;         ///< User-Agent header
    bool follow_redirects_ = true;   ///< Follow redirects
    long max_redirects_ = 10;        ///< Max redirect count
    size_t max_body_size_ = 10 * 1024 * 1024;  ///< 10 MB default
    std::string accept_ = "text/html,application/xhtml+xml";
};

/**
 * @brief Initialize curl globally (call once at program start)
 * @return true if initialization succeeded
 */
bool initialize_curl();

/**
 * @brief Cleanup curl globally (call once at program end)
 */
void cleanup_curl();

/**
 * @class CurlGlobalInit
 * @brief RAII class for curl global initialization
 * 
 * Create one instance in main() to ensure proper curl lifecycle.
 */
class CurlGlobalInit {
public:
    CurlGlobalInit() { initialize_curl(); }
    ~CurlGlobalInit() { cleanup_curl(); }
    
    CurlGlobalInit(const CurlGlobalInit&) = delete;
    CurlGlobalInit& operator=(const CurlGlobalInit&) = delete;
};

} // namespace crawler

#endif // HTTP_CLIENT_HPP
