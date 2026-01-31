#ifndef COMMON_HPP
#define COMMON_HPP

/**
 * @file common.hpp
 * @brief Common definitions and type aliases used throughout the web crawler
 * 
 * This header provides shared constants, type definitions, and configuration
 * structures that are used across multiple modules in the crawler.
 */

#include <string>
#include <vector>
#include <chrono>
#include <functional>
#include <memory>

namespace crawler {

/**
 * @brief Configuration structure for the web crawler
 * 
 * Contains all configurable parameters for crawler behavior including
 * thread count, depth limits, timeouts, and politeness settings.
 */
struct CrawlerConfig {
    std::string seed_url;                                      ///< Starting URL for crawling
    size_t max_threads = 4;                                    ///< Number of worker threads
    size_t max_depth = 3;                                      ///< Maximum crawl depth from seed
    size_t max_pages = 100;                                    ///< Maximum pages to crawl
    std::chrono::milliseconds request_delay{1000};             ///< Delay between requests to same host
    std::chrono::seconds connection_timeout{30};               ///< Connection timeout
    std::chrono::seconds read_timeout{30};                     ///< Read timeout
    bool respect_robots_txt = true;                            ///< Whether to respect robots.txt
    std::string user_agent = "WebCrawler/1.0";                 ///< User agent string
    std::vector<std::string> allowed_domains;                  ///< If set, only crawl these domains
    std::string output_file = "crawl_results.txt";             ///< Output file for results
    bool verbose = false;                                      ///< Enable verbose logging
};

/**
 * @brief Represents a URL with its metadata for crawling
 */
struct CrawlTask {
    std::string url;           ///< The URL to crawl
    size_t depth;              ///< Current depth from seed URL
    std::string parent_url;    ///< URL that linked to this one
    
    CrawlTask() : depth(0) {}
    CrawlTask(const std::string& u, size_t d, const std::string& parent = "")
        : url(u), depth(d), parent_url(parent) {}
};

/**
 * @brief Result of crawling a single page
 */
struct CrawlResult {
    std::string url;                    ///< The crawled URL
    int status_code;                    ///< HTTP status code
    std::string content_type;           ///< Content-Type header
    size_t content_length;              ///< Content length in bytes
    std::vector<std::string> links;     ///< Extracted links from the page
    std::string title;                  ///< Page title if available
    std::chrono::milliseconds duration; ///< Time taken to fetch
    std::string error_message;          ///< Error message if failed
    bool success;                       ///< Whether the crawl was successful
    
    CrawlResult() : status_code(0), content_length(0), 
                    duration(0), success(false) {}
};

/**
 * @brief Statistics about the crawling session
 */
struct CrawlStats {
    size_t pages_crawled = 0;
    size_t pages_failed = 0;
    size_t links_found = 0;
    size_t bytes_downloaded = 0;
    std::chrono::steady_clock::time_point start_time;
    std::chrono::steady_clock::time_point end_time;
    
    std::chrono::milliseconds elapsed() const {
        auto end = (end_time == std::chrono::steady_clock::time_point{}) 
                   ? std::chrono::steady_clock::now() 
                   : end_time;
        return std::chrono::duration_cast<std::chrono::milliseconds>(end - start_time);
    }
};

/**
 * @brief Log levels for the crawler
 */
enum class LogLevel {
    DEBUG,
    INFO,
    WARNING,
    ERROR
};

/**
 * @brief Type alias for result callback function
 */
using ResultCallback = std::function<void(const CrawlResult&)>;

} // namespace crawler

#endif // COMMON_HPP
