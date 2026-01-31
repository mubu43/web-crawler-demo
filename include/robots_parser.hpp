#ifndef ROBOTS_PARSER_HPP
#define ROBOTS_PARSER_HPP

/**
 * @file robots_parser.hpp
 * @brief Parser and cache for robots.txt files
 * 
 * Implements parsing of robots.txt files according to the Robots Exclusion
 * Protocol. Maintains a cache of parsed rules to avoid re-fetching.
 * 
 * DESIGN DECISIONS:
 * - Thread-safe cache with mutex protection
 * - Lazy loading of robots.txt files
 * - TTL-based cache expiration
 * - Fallback to allowing all on fetch failure
 */

#include "common.hpp"
#include "http_client.hpp"
#include <string>
#include <vector>
#include <unordered_map>
#include <mutex>
#include <chrono>
#include <regex>
#include <memory>

namespace crawler {

/**
 * @struct RobotRules
 * @brief Parsed rules from a robots.txt file
 */
struct RobotRules {
    std::vector<std::string> disallow;    ///< Disallowed path prefixes
    std::vector<std::string> allow;       ///< Explicitly allowed paths
    std::chrono::seconds crawl_delay{0};  ///< Crawl-Delay directive
    std::vector<std::string> sitemaps;    ///< Sitemap URLs
    bool loaded = false;                   ///< Whether rules were loaded
    std::chrono::steady_clock::time_point fetch_time;  ///< When fetched
    
    /**
     * @brief Check if a path is allowed by these rules
     * @param path The path to check
     * @return true if crawling is allowed
     */
    bool is_allowed(const std::string& path) const;
};

/**
 * @class RobotsParser
 * @brief Parses and caches robots.txt rules
 * 
 * This class fetches, parses, and caches robots.txt files for domains
 * being crawled. It provides methods to check if URLs are allowed
 * to be crawled according to the Robots Exclusion Protocol.
 * 
 * Thread Safety: All public methods are thread-safe.
 * 
 * Example usage:
 * @code
 * RobotsParser parser("MyBot/1.0");
 * if (parser.is_allowed("https://example.com/page")) {
 *     // OK to crawl
 * }
 * @endcode
 */
class RobotsParser {
public:
    /**
     * @brief Construct a robots parser
     * @param user_agent User agent to match in robots.txt
     * @param cache_ttl How long to cache robots.txt (default 1 hour)
     */
    explicit RobotsParser(
        const std::string& user_agent,
        std::chrono::seconds cache_ttl = std::chrono::seconds(3600)
    );
    
    /**
     * @brief Check if a URL is allowed to be crawled
     * @param url The URL to check
     * @return true if crawling is allowed
     * 
     * This method will fetch the robots.txt if not cached or expired.
     */
    bool is_allowed(const std::string& url);
    
    /**
     * @brief Get the crawl delay for a domain
     * @param url A URL on the domain
     * @return Crawl delay, or 0 if none specified
     */
    std::chrono::seconds get_crawl_delay(const std::string& url);
    
    /**
     * @brief Pre-fetch robots.txt for a domain
     * @param url A URL on the domain
     */
    void prefetch(const std::string& url);
    
    /**
     * @brief Clear the cache
     */
    void clear_cache();
    
    /**
     * @brief Get cache statistics
     */
    size_t cache_size() const;

private:
    /**
     * @brief Get or fetch rules for a domain
     */
    const RobotRules& get_rules(const std::string& domain);
    
    /**
     * @brief Fetch and parse robots.txt for a domain
     */
    RobotRules fetch_rules(const std::string& domain);
    
    /**
     * @brief Parse robots.txt content
     */
    RobotRules parse_robots_txt(const std::string& content);
    
    /**
     * @brief Extract domain from URL for cache key
     */
    static std::string get_domain_key(const std::string& url);
    
    /**
     * @brief Extract path from URL for matching
     */
    static std::string get_path(const std::string& url);
    
    /**
     * @brief Check if path matches a pattern
     */
    static bool path_matches(const std::string& pattern, const std::string& path);
    
    std::string user_agent_;                               ///< User agent to match
    std::chrono::seconds cache_ttl_;                       ///< Cache TTL
    std::unordered_map<std::string, RobotRules> cache_;    ///< Domain -> Rules cache
    mutable std::mutex cache_mutex_;                       ///< Protects cache
};

} // namespace crawler

#endif // ROBOTS_PARSER_HPP
