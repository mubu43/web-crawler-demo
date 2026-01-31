#ifndef URL_PARSER_HPP
#define URL_PARSER_HPP

/**
 * @file url_parser.hpp
 * @brief URL parsing and manipulation utilities
 * 
 * Provides functionality to parse URLs into components, normalize them,
 * resolve relative URLs, and validate URL formats.
 * 
 * DESIGN DECISIONS:
 * - Value semantics for ParsedUrl (copyable, lightweight)
 * - Static utility functions for URL operations
 * - RFC 3986 compliant URL parsing
 */

#include <string>
#include <optional>

namespace crawler {

/**
 * @struct ParsedUrl
 * @brief Represents the components of a parsed URL
 * 
 * A URL like "https://user:pass@example.com:8080/path?query=1#fragment"
 * would be parsed into:
 * - scheme: "https"
 * - host: "example.com"
 * - port: 8080
 * - path: "/path"
 * - query: "query=1"
 * - fragment: "fragment"
 * - userinfo: "user:pass"
 */
struct ParsedUrl {
    std::string scheme;      ///< Protocol (http, https, etc.)
    std::string host;        ///< Hostname or IP address
    int port = 0;            ///< Port number (0 means default)
    std::string path;        ///< Path component
    std::string query;       ///< Query string (without ?)
    std::string fragment;    ///< Fragment identifier (without #)
    std::string userinfo;    ///< User info (rarely used)
    
    /**
     * @brief Check if this is a valid parsed URL
     */
    bool is_valid() const { return !scheme.empty() && !host.empty(); }
    
    /**
     * @brief Get the default port for the scheme
     */
    int default_port() const;
    
    /**
     * @brief Get the effective port (specified or default)
     */
    int effective_port() const;
    
    /**
     * @brief Reconstruct the URL string
     */
    std::string to_string() const;
    
    /**
     * @brief Get origin (scheme + host + port)
     */
    std::string origin() const;
    
    /**
     * @brief Get the domain for robots.txt matching
     */
    std::string domain() const { return host; }
};

/**
 * @class UrlParser
 * @brief Static utility class for URL parsing operations
 * 
 * All methods are static - this class cannot be instantiated.
 * Provides URL parsing, normalization, and manipulation.
 */
class UrlParser {
public:
    UrlParser() = delete;  // Static class only
    
    /**
     * @brief Parse a URL string into its components
     * @param url The URL string to parse
     * @return Parsed URL structure, or nullopt if invalid
     */
    static std::optional<ParsedUrl> parse(const std::string& url);
    
    /**
     * @brief Normalize a URL for consistent comparison
     * @param url The URL to normalize
     * @return Normalized URL string
     * 
     * Normalization includes:
     * - Lowercasing scheme and host
     * - Removing default ports
     * - Removing trailing slashes
     * - Decoding unnecessary percent-encoding
     * - Removing fragments
     */
    static std::string normalize(const std::string& url);
    
    /**
     * @brief Resolve a relative URL against a base URL
     * @param base The base URL
     * @param relative The relative URL to resolve
     * @return Absolute URL, or empty string if resolution fails
     * 
     * Examples:
     * - resolve("http://example.com/a/b", "../c") -> "http://example.com/c"
     * - resolve("http://example.com/a/", "b") -> "http://example.com/a/b"
     */
    static std::string resolve(const std::string& base, const std::string& relative);
    
    /**
     * @brief Check if a URL is valid for crawling
     * @param url The URL to validate
     * @return true if the URL can be crawled
     * 
     * Validates scheme (http/https), host presence, and format.
     */
    static bool is_valid_http_url(const std::string& url);
    
    /**
     * @brief Check if two URLs are on the same domain
     */
    static bool same_domain(const std::string& url1, const std::string& url2);
    
    /**
     * @brief Extract the domain from a URL
     */
    static std::string get_domain(const std::string& url);
    
    /**
     * @brief URL encode a string
     */
    static std::string encode(const std::string& str);
    
    /**
     * @brief URL decode a string
     */
    static std::string decode(const std::string& str);
    
    /**
     * @brief Remove fragment from URL
     */
    static std::string remove_fragment(const std::string& url);

private:
    /**
     * @brief Remove dot segments from path (RFC 3986)
     */
    static std::string remove_dot_segments(const std::string& path);
};

} // namespace crawler

#endif // URL_PARSER_HPP
