/**
 * @file http_client.cpp
 * @brief HTTP client implementation using libcurl
 * 
 * Implements HTTP fetching using libcurl with RAII resource management.
 * This is a crucial module demonstrating proper resource management.
 * 
 * KEY IMPLEMENTATION DETAILS:
 * 
 * 1. RAII for CURL Handles:
 *    CurlHandle class wraps CURL* and ensures cleanup via destructor.
 *    Move semantics allow transferring ownership.
 * 
 * 2. Callback-based Data Collection:
 *    libcurl uses callbacks to deliver data. We use a std::string
 *    as the write buffer, passed through CURLOPT_WRITEDATA.
 * 
 * 3. Error Handling:
 *    All curl errors are checked and converted to meaningful error messages.
 *    The HttpResponse struct indicates success/failure.
 * 
 * 4. Thread Safety:
 *    - curl_global_init() must be called once (in main thread)
 *    - Each HttpClient instance is NOT thread-safe
 *    - Each thread should have its own HttpClient
 */

#include "http_client.hpp"
#include <curl/curl.h>
#include <stdexcept>
#include <cstring>
#include <atomic>

namespace crawler {

// Atomic flag to ensure curl is initialized only once
static std::atomic<bool> curl_initialized{false};

/**
 * @brief Write callback for libcurl
 * 
 * Called by libcurl when data is received. Appends data to a std::string.
 */
static size_t write_callback(char* ptr, size_t size, size_t nmemb, void* userdata) {
    size_t total_size = size * nmemb;
    std::string* buffer = static_cast<std::string*>(userdata);
    
    try {
        buffer->append(ptr, total_size);
    } catch (...) {
        return 0;  // Signal error to curl
    }
    
    return total_size;
}

/**
 * @brief Header callback for libcurl
 * 
 * Called for each header line received.
 */
static size_t header_callback(char* buffer, size_t size, size_t nitems, void* userdata) {
    size_t total_size = size * nitems;
    std::string* headers = static_cast<std::string*>(userdata);
    
    try {
        headers->append(buffer, total_size);
    } catch (...) {
        return 0;
    }
    
    return total_size;
}

// ============================================================================
// CurlHandle Implementation
// ============================================================================

CurlHandle::CurlHandle() : handle_(nullptr) {
    handle_ = curl_easy_init();
    if (!handle_) {
        throw std::runtime_error("Failed to initialize CURL handle");
    }
}

CurlHandle::~CurlHandle() {
    if (handle_) {
        curl_easy_cleanup(handle_);
        handle_ = nullptr;
    }
}

CurlHandle::CurlHandle(CurlHandle&& other) noexcept : handle_(other.handle_) {
    other.handle_ = nullptr;
}

CurlHandle& CurlHandle::operator=(CurlHandle&& other) noexcept {
    if (this != &other) {
        if (handle_) {
            curl_easy_cleanup(handle_);
        }
        handle_ = other.handle_;
        other.handle_ = nullptr;
    }
    return *this;
}

void CurlHandle::reset() {
    if (handle_) {
        curl_easy_reset(handle_);
    }
}

// ============================================================================
// HttpClient Implementation
// ============================================================================

HttpClient::HttpClient() 
    : user_agent_("WebCrawler/1.0 (+https://github.com/webcrawler)") {
    configure_common_options();
}

HttpClient::~HttpClient() = default;

HttpClient::HttpClient(HttpClient&&) noexcept = default;
HttpClient& HttpClient::operator=(HttpClient&&) noexcept = default;

void HttpClient::configure_common_options() {
    CURL* curl = handle_.get();
    if (!curl) return;
    
    // Set user agent
    curl_easy_setopt(curl, CURLOPT_USERAGENT, user_agent_.c_str());
    
    // Follow redirects
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, follow_redirects_ ? 1L : 0L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, max_redirects_);
    
    // Timeouts
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, connection_timeout_);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, timeout_);
    
    // Accept compressed responses
    curl_easy_setopt(curl, CURLOPT_ACCEPT_ENCODING, "gzip, deflate");
    
    // Don't include headers in body
    curl_easy_setopt(curl, CURLOPT_HEADER, 0L);
    
    // Verify SSL certificates
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
    
    // Set Accept header
    if (!accept_.empty()) {
        struct curl_slist* headers = nullptr;
        std::string accept_header = "Accept: " + accept_;
        headers = curl_slist_append(headers, accept_header.c_str());
        curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    }
}

HttpResponse HttpClient::get(const std::string& url) {
    return perform_request(url, false);
}

HttpResponse HttpClient::head(const std::string& url) {
    return perform_request(url, true);
}

HttpResponse HttpClient::perform_request(const std::string& url, bool head_only) {
    HttpResponse response;
    
    CURL* curl = handle_.get();
    if (!curl) {
        response.error = "CURL handle not initialized";
        return response;
    }
    
    // Reset handle for new request
    handle_.reset();
    configure_common_options();
    
    // Set URL
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    
    // Set HEAD or GET
    if (head_only) {
        curl_easy_setopt(curl, CURLOPT_NOBODY, 1L);
    } else {
        curl_easy_setopt(curl, CURLOPT_HTTPGET, 1L);
    }
    
    // Set write callback
    std::string body;
    std::string headers_str;
    
    if (!head_only) {
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_callback);
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, &body);
    }
    
    curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, header_callback);
    curl_easy_setopt(curl, CURLOPT_HEADERDATA, &headers_str);
    
    // Perform request
    CURLcode res = curl_easy_perform(curl);
    
    if (res != CURLE_OK) {
        response.error = curl_easy_strerror(res);
        return response;
    }
    
    // Get response info
    long status_code;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status_code);
    response.status_code = static_cast<int>(status_code);
    
    char* effective_url = nullptr;
    curl_easy_getinfo(curl, CURLINFO_EFFECTIVE_URL, &effective_url);
    if (effective_url) {
        response.effective_url = effective_url;
    }
    
    char* content_type = nullptr;
    curl_easy_getinfo(curl, CURLINFO_CONTENT_TYPE, &content_type);
    if (content_type) {
        response.content_type = content_type;
    }
    
    curl_off_t content_length;
    curl_easy_getinfo(curl, CURLINFO_CONTENT_LENGTH_DOWNLOAD_T, &content_length);
    response.content_length = content_length > 0 ? static_cast<size_t>(content_length) : body.size();
    
    response.body = std::move(body);
    response.success = (status_code >= 200 && status_code < 400);
    
    return response;
}

void HttpClient::set_connection_timeout(long seconds) {
    connection_timeout_ = seconds;
    if (handle_) {
        curl_easy_setopt(handle_.get(), CURLOPT_CONNECTTIMEOUT, seconds);
    }
}

void HttpClient::set_timeout(long seconds) {
    timeout_ = seconds;
    if (handle_) {
        curl_easy_setopt(handle_.get(), CURLOPT_TIMEOUT, seconds);
    }
}

void HttpClient::set_user_agent(const std::string& user_agent) {
    user_agent_ = user_agent;
    if (handle_) {
        curl_easy_setopt(handle_.get(), CURLOPT_USERAGENT, user_agent_.c_str());
    }
}

void HttpClient::set_follow_redirects(bool follow, long max_redirects) {
    follow_redirects_ = follow;
    max_redirects_ = max_redirects;
    if (handle_) {
        curl_easy_setopt(handle_.get(), CURLOPT_FOLLOWLOCATION, follow ? 1L : 0L);
        curl_easy_setopt(handle_.get(), CURLOPT_MAXREDIRS, max_redirects);
    }
}

void HttpClient::set_max_body_size(size_t bytes) {
    max_body_size_ = bytes;
    if (handle_) {
        curl_easy_setopt(handle_.get(), CURLOPT_MAXFILESIZE_LARGE, 
                        static_cast<curl_off_t>(bytes));
    }
}

void HttpClient::set_accept(const std::string& accept) {
    accept_ = accept;
    // Will be applied on next configure_common_options call
}

// ============================================================================
// Global curl functions
// ============================================================================

bool initialize_curl() {
    bool expected = false;
    if (curl_initialized.compare_exchange_strong(expected, true)) {
        CURLcode res = curl_global_init(CURL_GLOBAL_ALL);
        if (res != CURLE_OK) {
            curl_initialized = false;
            return false;
        }
    }
    return true;
}

void cleanup_curl() {
    bool expected = true;
    if (curl_initialized.compare_exchange_strong(expected, false)) {
        curl_global_cleanup();
    }
}

} // namespace crawler
