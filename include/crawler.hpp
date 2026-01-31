#ifndef CRAWLER_HPP
#define CRAWLER_HPP

/**
 * @file crawler.hpp
 * @brief Main crawler orchestrator
 * 
 * The Crawler class is the main entry point for the web crawler.
 * It coordinates all components: thread pool, URL frontier, HTTP client,
 * HTML parser, and robots.txt handling.
 * 
 * DESIGN DECISIONS:
 * - Facade pattern: provides simple interface hiding complexity
 * - Composition: owns and coordinates all sub-components
 * - Event-driven: supports callbacks for crawl results
 * - Graceful shutdown: can be stopped at any time
 */

#include "common.hpp"
#include "thread_pool.hpp"
#include "url_frontier.hpp"
#include "robots_parser.hpp"
#include <memory>
#include <atomic>
#include <fstream>

namespace crawler {

/**
 * @class Crawler
 * @brief Main web crawler orchestrator
 * 
 * This class coordinates all crawler components and provides
 * the main interface for running the crawler.
 * 
 * Usage:
 * @code
 * CrawlerConfig config;
 * config.seed_url = "https://example.com";
 * config.max_threads = 4;
 * config.max_depth = 3;
 * 
 * Crawler crawler(config);
 * crawler.start();
 * crawler.wait();
 * 
 * auto stats = crawler.get_stats();
 * @endcode
 */
class Crawler {
public:
    /**
     * @brief Construct a crawler with the given configuration
     * @param config Crawler configuration
     */
    explicit Crawler(const CrawlerConfig& config);
    
    /**
     * @brief Destructor - ensures crawler is stopped
     */
    ~Crawler();
    
    // Non-copyable
    Crawler(const Crawler&) = delete;
    Crawler& operator=(const Crawler&) = delete;
    
    /**
     * @brief Start the crawler
     * 
     * Initializes all components and begins crawling from the seed URL.
     * This method returns immediately; crawling happens in background threads.
     */
    void start();
    
    /**
     * @brief Stop the crawler gracefully
     * 
     * Signals all threads to stop after completing their current task.
     */
    void stop();
    
    /**
     * @brief Wait for crawling to complete
     * 
     * Blocks until all URLs have been processed or max_pages reached.
     */
    void wait();
    
    /**
     * @brief Check if crawler is running
     */
    bool is_running() const { return running_; }
    
    /**
     * @brief Get current statistics
     */
    CrawlStats get_stats() const;
    
    /**
     * @brief Set callback for crawl results
     * @param callback Function called for each crawled page
     */
    void set_result_callback(ResultCallback callback);
    
    /**
     * @brief Add a URL to the crawl queue
     * @param url URL to add
     * @param depth Depth of this URL
     * @return true if added, false if duplicate or filtered
     */
    bool add_url(const std::string& url, size_t depth = 0);

private:
    /**
     * @brief Worker function run by each thread
     */
    void worker_loop();
    
    /**
     * @brief Process a single URL
     * @param task The crawl task to process
     * @return CrawlResult with the results
     */
    CrawlResult process_url(const CrawlTask& task);
    
    /**
     * @brief Check if URL should be crawled
     */
    bool should_crawl(const std::string& url) const;
    
    /**
     * @brief Check if URL domain is allowed
     */
    bool is_domain_allowed(const std::string& url) const;
    
    /**
     * @brief Log a message
     */
    void log(LogLevel level, const std::string& message) const;
    
    /**
     * @brief Write result to output file
     */
    void write_result(const CrawlResult& result);
    
    CrawlerConfig config_;                          ///< Configuration
    std::unique_ptr<ThreadPool> thread_pool_;       ///< Thread pool
    std::unique_ptr<UrlFrontier> frontier_;         ///< URL queue
    std::unique_ptr<RobotsParser> robots_;          ///< Robots.txt handler
    
    std::atomic<bool> running_{false};              ///< Running state
    std::atomic<bool> stopping_{false};             ///< Stopping flag
    mutable CrawlStats stats_;                      ///< Statistics
    mutable std::mutex stats_mutex_;                ///< Protects stats
    
    ResultCallback result_callback_;                ///< Result callback
    
    std::ofstream output_file_;                     ///< Output file
    std::mutex output_mutex_;                       ///< Protects output
    
    std::vector<std::thread> worker_threads_;       ///< Worker threads
    std::mutex workers_mutex_;                      ///< Protects workers
    std::condition_variable completion_cv_;         ///< For wait()
};

} // namespace crawler

#endif // CRAWLER_HPP
