/**
 * @file url_parser.cpp
 * @brief URL parsing implementation
 * 
 * Implements URL parsing according to RFC 3986. This module handles:
 * - Parsing URLs into components (scheme, host, port, path, query, fragment)
 * - Normalizing URLs for consistent comparison
 * - Resolving relative URLs against base URLs
 * - URL encoding/decoding
 * 
 * KEY IMPLEMENTATION DETAILS:
 * 
 * 1. URL Parsing:
 *    Uses a state-machine approach to parse URL components.
 *    Handles edge cases like missing schemes, default ports, etc.
 * 
 * 2. URL Resolution:
 *    Implements RFC 3986 Section 5 reference resolution algorithm.
 *    Handles relative paths, ".." segments, and absolute paths.
 * 
 * 3. Normalization:
 *    - Lowercase scheme and host
 *    - Remove default ports (80 for http, 443 for https)
 *    - Remove fragments (for crawl deduplication)
 *    - Normalize path segments
 */

#include "url_parser.hpp"
#include <algorithm>
#include <cctype>
#include <sstream>
#include <regex>

namespace crawler {

int ParsedUrl::default_port() const {
    if (scheme == "http") return 80;
    if (scheme == "https") return 443;
    if (scheme == "ftp") return 21;
    return 0;
}

int ParsedUrl::effective_port() const {
    return port > 0 ? port : default_port();
}

std::string ParsedUrl::to_string() const {
    std::ostringstream oss;
    
    if (!scheme.empty()) {
        oss << scheme << "://";
    }
    
    if (!userinfo.empty()) {
        oss << userinfo << "@";
    }
    
    oss << host;
    
    if (port > 0 && port != default_port()) {
        oss << ":" << port;
    }
    
    if (path.empty() || path[0] != '/') {
        oss << "/";
    }
    oss << path;
    
    if (!query.empty()) {
        oss << "?" << query;
    }
    
    if (!fragment.empty()) {
        oss << "#" << fragment;
    }
    
    return oss.str();
}

std::string ParsedUrl::origin() const {
    std::ostringstream oss;
    oss << scheme << "://" << host;
    if (port > 0 && port != default_port()) {
        oss << ":" << port;
    }
    return oss.str();
}

std::optional<ParsedUrl> UrlParser::parse(const std::string& url) {
    if (url.empty()) {
        return std::nullopt;
    }
    
    ParsedUrl result;
    std::string remaining = url;
    
    // Find scheme
    size_t scheme_end = remaining.find("://");
    if (scheme_end != std::string::npos) {
        result.scheme = remaining.substr(0, scheme_end);
        // Lowercase scheme
        std::transform(result.scheme.begin(), result.scheme.end(), 
                      result.scheme.begin(), ::tolower);
        remaining = remaining.substr(scheme_end + 3);
    } else {
        // No scheme - invalid for our purposes
        return std::nullopt;
    }
    
    // Find fragment first (to remove it from processing)
    size_t fragment_pos = remaining.find('#');
    if (fragment_pos != std::string::npos) {
        result.fragment = remaining.substr(fragment_pos + 1);
        remaining = remaining.substr(0, fragment_pos);
    }
    
    // Find query
    size_t query_pos = remaining.find('?');
    if (query_pos != std::string::npos) {
        result.query = remaining.substr(query_pos + 1);
        remaining = remaining.substr(0, query_pos);
    }
    
    // Find path
    size_t path_pos = remaining.find('/');
    if (path_pos != std::string::npos) {
        result.path = remaining.substr(path_pos);
        remaining = remaining.substr(0, path_pos);
    } else {
        result.path = "/";
    }
    
    // Now remaining is [userinfo@]host[:port]
    
    // Find userinfo
    size_t at_pos = remaining.find('@');
    if (at_pos != std::string::npos) {
        result.userinfo = remaining.substr(0, at_pos);
        remaining = remaining.substr(at_pos + 1);
    }
    
    // Find port
    // Handle IPv6 addresses like [::1]:8080
    size_t port_pos;
    if (!remaining.empty() && remaining[0] == '[') {
        size_t bracket_end = remaining.find(']');
        if (bracket_end != std::string::npos) {
            port_pos = remaining.find(':', bracket_end);
        } else {
            port_pos = std::string::npos;
        }
    } else {
        port_pos = remaining.rfind(':');
    }
    
    if (port_pos != std::string::npos) {
        std::string port_str = remaining.substr(port_pos + 1);
        try {
            result.port = std::stoi(port_str);
        } catch (...) {
            result.port = 0;
        }
        remaining = remaining.substr(0, port_pos);
    }
    
    // Remaining is host
    result.host = remaining;
    
    // Lowercase host
    std::transform(result.host.begin(), result.host.end(),
                  result.host.begin(), ::tolower);
    
    // Remove brackets from IPv6
    if (!result.host.empty() && result.host[0] == '[' && result.host.back() == ']') {
        result.host = result.host.substr(1, result.host.size() - 2);
    }
    
    if (result.host.empty()) {
        return std::nullopt;
    }
    
    return result;
}

std::string UrlParser::normalize(const std::string& url) {
    auto parsed = parse(url);
    if (!parsed) {
        return url;
    }
    
    // Normalize path
    parsed->path = remove_dot_segments(parsed->path);
    
    // Remove default port
    if (parsed->port == parsed->default_port()) {
        parsed->port = 0;
    }
    
    // Remove fragment for crawl deduplication
    parsed->fragment.clear();
    
    // Remove trailing slash from path (except for root)
    if (parsed->path.size() > 1 && parsed->path.back() == '/') {
        parsed->path.pop_back();
    }
    
    return parsed->to_string();
}

std::string UrlParser::resolve(const std::string& base, const std::string& relative) {
    // Handle empty relative
    if (relative.empty()) {
        return base;
    }
    
    // Check if relative is actually absolute
    if (relative.find("://") != std::string::npos) {
        return normalize(relative);
    }
    
    auto base_parsed = parse(base);
    if (!base_parsed) {
        return "";
    }
    
    ParsedUrl result;
    result.scheme = base_parsed->scheme;
    
    if (relative[0] == '/') {
        if (relative.size() > 1 && relative[1] == '/') {
            // Protocol-relative URL: //host/path
            return resolve(base_parsed->scheme + ":" + relative, "");
        }
        // Absolute path
        result.host = base_parsed->host;
        result.port = base_parsed->port;
        
        size_t query_pos = relative.find('?');
        if (query_pos != std::string::npos) {
            result.path = relative.substr(0, query_pos);
            result.query = relative.substr(query_pos + 1);
        } else {
            result.path = relative;
        }
    } else if (relative[0] == '?') {
        // Query only
        result.host = base_parsed->host;
        result.port = base_parsed->port;
        result.path = base_parsed->path;
        result.query = relative.substr(1);
    } else if (relative[0] == '#') {
        // Fragment only (we ignore fragments but handle them)
        result.host = base_parsed->host;
        result.port = base_parsed->port;
        result.path = base_parsed->path;
        result.query = base_parsed->query;
        result.fragment = relative.substr(1);
    } else {
        // Relative path
        result.host = base_parsed->host;
        result.port = base_parsed->port;
        
        // Get base path directory
        std::string base_dir = base_parsed->path;
        size_t last_slash = base_dir.rfind('/');
        if (last_slash != std::string::npos) {
            base_dir = base_dir.substr(0, last_slash + 1);
        } else {
            base_dir = "/";
        }
        
        size_t query_pos = relative.find('?');
        std::string rel_path;
        if (query_pos != std::string::npos) {
            rel_path = relative.substr(0, query_pos);
            result.query = relative.substr(query_pos + 1);
        } else {
            rel_path = relative;
        }
        
        result.path = base_dir + rel_path;
    }
    
    result.path = remove_dot_segments(result.path);
    
    return normalize(result.to_string());
}

bool UrlParser::is_valid_http_url(const std::string& url) {
    auto parsed = parse(url);
    if (!parsed) {
        return false;
    }
    
    return (parsed->scheme == "http" || parsed->scheme == "https") &&
           !parsed->host.empty();
}

bool UrlParser::same_domain(const std::string& url1, const std::string& url2) {
    return get_domain(url1) == get_domain(url2);
}

std::string UrlParser::get_domain(const std::string& url) {
    auto parsed = parse(url);
    if (!parsed) {
        return "";
    }
    return parsed->host;
}

std::string UrlParser::encode(const std::string& str) {
    std::ostringstream encoded;
    encoded.fill('0');
    encoded << std::hex;
    
    for (char c : str) {
        if (isalnum(static_cast<unsigned char>(c)) || 
            c == '-' || c == '_' || c == '.' || c == '~') {
            encoded << c;
        } else {
            encoded << '%' << std::setw(2) << std::uppercase 
                   << static_cast<int>(static_cast<unsigned char>(c));
        }
    }
    
    return encoded.str();
}

std::string UrlParser::decode(const std::string& str) {
    std::ostringstream decoded;
    
    for (size_t i = 0; i < str.size(); ++i) {
        if (str[i] == '%' && i + 2 < str.size()) {
            std::string hex = str.substr(i + 1, 2);
            try {
                int value = std::stoi(hex, nullptr, 16);
                decoded << static_cast<char>(value);
                i += 2;
            } catch (...) {
                decoded << str[i];
            }
        } else if (str[i] == '+') {
            decoded << ' ';
        } else {
            decoded << str[i];
        }
    }
    
    return decoded.str();
}

std::string UrlParser::remove_fragment(const std::string& url) {
    size_t pos = url.find('#');
    if (pos != std::string::npos) {
        return url.substr(0, pos);
    }
    return url;
}

std::string UrlParser::remove_dot_segments(const std::string& path) {
    if (path.empty()) {
        return "/";
    }
    
    std::vector<std::string> segments;
    std::istringstream stream(path);
    std::string segment;
    
    bool absolute = !path.empty() && path[0] == '/';
    
    while (std::getline(stream, segment, '/')) {
        if (segment == "..") {
            if (!segments.empty() && segments.back() != "..") {
                segments.pop_back();
            }
        } else if (segment != "." && !segment.empty()) {
            segments.push_back(segment);
        }
    }
    
    std::ostringstream result;
    if (absolute) {
        result << "/";
    }
    
    for (size_t i = 0; i < segments.size(); ++i) {
        if (i > 0) {
            result << "/";
        }
        result << segments[i];
    }
    
    std::string res = result.str();
    
    // Preserve trailing slash if original had one (and it's not just "/")
    if (path.size() > 1 && path.back() == '/' && (res.empty() || res.back() != '/')) {
        res += '/';
    }
    
    return res.empty() ? "/" : res;
}

} // namespace crawler
