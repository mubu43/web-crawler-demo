#ifndef URL_FRONTIER_HPP
#define URL_FRONTIER_HPP

/**
 * @file url_frontier.hpp
 * @brief Thread-safe URL queue with deduplication and politeness
 * 
 * The URL Frontier manages the queue of URLs to be crawled. It ensures:
 * - No URL is crawled twice (deduplication)
 * - Politeness delays between requests to the same domain
 * - Thread-safe access from multiple worker threads
 * 
 * DESIGN DECISIONS:
 * - Uses unordered_set for O(1) duplicate checking
 * - Per-domain tracking for politeness delays
 * - Priority-based dequeuing (could be extended for more sophisticated scheduling)
 * - Condition variable for efficient blocking when queue is empty
 */

#include "common.hpp"
#include <string>
#include <queue>
#include <unordered_set>
#include <unordered_map>
#include <mutex>
#include <condition_variable>
#include <chrono>
#include <optional>

namespace crawler {

/**
 * @class UrlFrontier
 * @brief Thread-safe queue of URLs to crawl with deduplication
 * 
 * The frontier maintains:
 * 1. A set of seen URLs to avoid duplicates
 * 2. A set of completed URLs
 * 3. Per-domain last-access times for politeness
 * 4. A queue of pending URLs
 * 
 * Thread Safety: All public methods are thread-safe.
 * 
 * Usage Pattern:
 * 1. Add seed URL with add()
 * 2. Worker threads call get_next() to get work
 * 3. After processing, call mark_complete()
 * 4. Extracted links are added with add()
 */
class UrlFrontier {
public:
    /**
     * @brief Construct a URL frontier
     * @param politeness_delay Minimum delay between requests to same domain
     */
    explicit UrlFrontier(std::chrono::milliseconds politeness_delay = std::chrono::milliseconds(1000));
    
    /**
     * @brief Add a URL to the frontier
     * @param task The crawl task to add
     * @return true if URL was added, false if duplicate
     */
    bool add(const CrawlTask& task);
    
    /**
     * @brief Add multiple URLs at once
     * @param tasks Vector of tasks to add
     * @return Number of URLs actually added (non-duplicates)
     */
    size_t add_batch(const std::vector<CrawlTask>& tasks);
    
    /**
     * @brief Get the next URL to crawl
     * @param timeout Maximum time to wait for a URL
     * @return CrawlTask if available, nullopt if timeout or stopped
     * 
     * This method blocks if the queue is empty, waiting for new URLs
     * or until the timeout expires. It respects politeness delays.
     */
    std::optional<CrawlTask> get_next(std::chrono::milliseconds timeout = std::chrono::milliseconds(5000));
    
    /**
     * @brief Mark a URL as completed
     * @param url The completed URL
     */
    void mark_complete(const std::string& url);
    
    /**
     * @brief Mark a URL as failed
     * @param url The failed URL
     */
    void mark_failed(const std::string& url);
    
    /**
     * @brief Check if a URL has been seen
     */
    bool has_seen(const std::string& url) const;
    
    /**
     * @brief Check if crawling is complete (queue empty and no pending)
     */
    bool is_complete() const;
    
    /**
     * @brief Get number of pending URLs
     */
    size_t pending_count() const;
    
    /**
     * @brief Get number of completed URLs
     */
    size_t completed_count() const;
    
    /**
     * @brief Get number of failed URLs
     */
    size_t failed_count() const;
    
    /**
     * @brief Get total URLs seen
     */
    size_t seen_count() const;
    
    /**
     * @brief Get number of URLs currently being processed
     */
    size_t in_progress_count() const;
    
    /**
     * @brief Stop the frontier (unblocks all waiting threads)
     */
    void stop();
    
    /**
     * @brief Clear all URLs and reset state
     */
    void clear();
    
    /**
     * @brief Set maximum number of URLs to accept
     */
    void set_max_urls(size_t max);
    
    /**
     * @brief Set politeness delay
     */
    void set_politeness_delay(std::chrono::milliseconds delay);

private:
    /**
     * @brief Get domain from URL for politeness tracking
     */
    static std::string get_domain(const std::string& url);
    
    /**
     * @brief Check if we can access a domain now (politeness)
     */
    bool can_access_domain(const std::string& domain) const;
    
    /**
     * @brief Record access to a domain
     */
    void record_domain_access(const std::string& domain);
    
    /**
     * @brief Normalize URL for deduplication
     */
    static std::string normalize_url(const std::string& url);
    
    std::queue<CrawlTask> pending_;                    ///< Queue of URLs to crawl
    std::unordered_set<std::string> seen_;             ///< All URLs seen
    std::unordered_set<std::string> completed_;        ///< Completed URLs
    std::unordered_set<std::string> failed_;           ///< Failed URLs
    std::unordered_set<std::string> in_progress_;      ///< Currently being processed
    
    std::unordered_map<std::string, std::chrono::steady_clock::time_point> 
        domain_last_access_;                           ///< Per-domain access times
    
    std::chrono::milliseconds politeness_delay_;       ///< Delay between domain accesses
    size_t max_urls_ = 0;                              ///< Max URLs (0 = unlimited)
    
    mutable std::mutex mutex_;                         ///< Protects all state
    std::condition_variable cv_;                       ///< For blocking get_next
    bool stopped_ = false;                             ///< Stop flag
};

} // namespace crawler

#endif // URL_FRONTIER_HPP
