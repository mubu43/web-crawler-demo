/**
 * @file crawler.cpp
 * @brief Main crawler implementation
 * 
 * This is the main orchestrator that ties all components together.
 * It manages the crawl process from start to finish.
 * 
 * KEY IMPLEMENTATION DETAILS:
 * 
 * 1. Initialization:
 *    Creates thread pool, URL frontier, and robots parser.
 *    Adds seed URL to frontier to start crawling.
 * 
 * 2. Worker Loop:
 *    Each worker thread runs a loop: get URL -> fetch -> parse -> add links.
 *    Workers continue until frontier is empty or stop is requested.
 * 
 * 3. Graceful Shutdown:
 *    stop() sets a flag that workers check. They finish current work
 *    before exiting. wait() blocks until all workers are done.
 * 
 * 4. Statistics:
 *    Maintains thread-safe counters for crawled/failed pages, links, bytes.
 */

#include "crawler.hpp"
#include "http_client.hpp"
#include "html_parser.hpp"
#include "url_parser.hpp"
#include <iostream>
#include <iomanip>
#include <chrono>
#include <sstream>

namespace crawler {

Crawler::Crawler(const CrawlerConfig& config) : config_(config) {
    // Create components
    frontier_ = std::make_unique<UrlFrontier>(config.request_delay);
    frontier_->set_max_urls(config.max_pages * 10);  // Allow discovering more URLs than we crawl
    
    robots_ = std::make_unique<RobotsParser>(config.user_agent);
    
    // Don't create thread pool yet - wait for start()
}

Crawler::~Crawler() {
    stop();
    wait();
}

void Crawler::start() {
    if (running_) {
        return;
    }
    
    // Initialize stats
    stats_ = CrawlStats{};
    stats_.start_time = std::chrono::steady_clock::now();
    
    // Open output file
    if (!config_.output_file.empty()) {
        output_file_.open(config_.output_file, std::ios::out | std::ios::trunc);
        if (!output_file_) {
            log(LogLevel::WARNING, "Failed to open output file: " + config_.output_file);
        }
    }
    
    // Add seed URL
    if (!add_url(config_.seed_url, 0)) {
        log(LogLevel::ERROR, "Failed to add seed URL: " + config_.seed_url);
        return;
    }
    
    running_ = true;
    stopping_ = false;
    
    log(LogLevel::INFO, "Starting crawler with " + std::to_string(config_.max_threads) + " threads");
    log(LogLevel::INFO, "Seed URL: " + config_.seed_url);
    log(LogLevel::INFO, "Max depth: " + std::to_string(config_.max_depth));
    log(LogLevel::INFO, "Max pages: " + std::to_string(config_.max_pages));
    
    // Start worker threads
    worker_threads_.clear();
    for (size_t i = 0; i < config_.max_threads; ++i) {
        worker_threads_.emplace_back(&Crawler::worker_loop, this);
    }
}

void Crawler::stop() {
    if (!running_ || stopping_) {
        return;
    }
    
    log(LogLevel::INFO, "Stopping crawler...");
    stopping_ = true;
    frontier_->stop();
}

void Crawler::wait() {
    for (auto& thread : worker_threads_) {
        if (thread.joinable()) {
            thread.join();
        }
    }
    worker_threads_.clear();
    
    running_ = false;
    
    // Record end time
    {
        std::lock_guard<std::mutex> lock(stats_mutex_);
        stats_.end_time = std::chrono::steady_clock::now();
    }
    
    // Close output file
    if (output_file_.is_open()) {
        output_file_.close();
    }
    
    // Print final stats
    auto stats = get_stats();
    log(LogLevel::INFO, "Crawling complete!");
    log(LogLevel::INFO, "Pages crawled: " + std::to_string(stats.pages_crawled));
    log(LogLevel::INFO, "Pages failed: " + std::to_string(stats.pages_failed));
    log(LogLevel::INFO, "Links found: " + std::to_string(stats.links_found));
    log(LogLevel::INFO, "Bytes downloaded: " + std::to_string(stats.bytes_downloaded));
    log(LogLevel::INFO, "Time elapsed: " + std::to_string(stats.elapsed().count()) + " ms");
}

CrawlStats Crawler::get_stats() const {
    std::lock_guard<std::mutex> lock(stats_mutex_);
    return stats_;
}

void Crawler::set_result_callback(ResultCallback callback) {
    result_callback_ = std::move(callback);
}

bool Crawler::add_url(const std::string& url, size_t depth) {
    if (!UrlParser::is_valid_http_url(url)) {
        return false;
    }
    
    if (!should_crawl(url)) {
        return false;
    }
    
    CrawlTask task(url, depth);
    return frontier_->add(task);
}

void Crawler::worker_loop() {
    // Each thread has its own HTTP client (libcurl handles are not thread-safe)
    HttpClient client;
    client.set_user_agent(config_.user_agent);
    client.set_timeout(static_cast<long>(config_.read_timeout.count()));
    client.set_connection_timeout(static_cast<long>(config_.connection_timeout.count()));
    
    while (!stopping_) {
        // Check if we've reached max pages
        {
            std::lock_guard<std::mutex> lock(stats_mutex_);
            if (stats_.pages_crawled >= config_.max_pages) {
                log(LogLevel::INFO, "Reached max pages limit");
                break;
            }
        }
        
        // Get next URL to crawl
        auto task = frontier_->get_next(std::chrono::milliseconds(1000));
        if (!task) {
            // Check if we're done
            if (frontier_->is_complete()) {
                break;
            }
            continue;
        }
        
        // Check depth
        if (task->depth > config_.max_depth) {
            frontier_->mark_complete(task->url);
            continue;
        }
        
        // Check robots.txt
        if (config_.respect_robots_txt && !robots_->is_allowed(task->url)) {
            if (config_.verbose) {
                log(LogLevel::DEBUG, "Blocked by robots.txt: " + task->url);
            }
            frontier_->mark_complete(task->url);
            continue;
        }
        
        // Crawl the page
        if (config_.verbose) {
            log(LogLevel::DEBUG, "Crawling: " + task->url);
        }
        
        auto start_time = std::chrono::steady_clock::now();
        auto response = client.get(task->url);
        auto end_time = std::chrono::steady_clock::now();
        
        CrawlResult result;
        result.url = task->url;
        result.status_code = response.status_code;
        result.content_type = response.content_type;
        result.content_length = response.content_length;
        result.duration = std::chrono::duration_cast<std::chrono::milliseconds>(end_time - start_time);
        result.success = response.success;
        result.error_message = response.error;
        
        if (response.success) {
            // Parse HTML for links and title
            if (HtmlParser::is_html_content(response.content_type)) {
                result.title = HtmlParser::extract_title(response.body);
                
                auto links = HtmlParser::extract_links(response.body, response.effective_url);
                links = HtmlParser::filter_crawlable(links, response.effective_url);
                
                result.links = links;
                
                // Add discovered links to frontier
                std::vector<CrawlTask> new_tasks;
                for (const auto& link : links) {
                    if (should_crawl(link)) {
                        new_tasks.emplace_back(link, task->depth + 1, task->url);
                    }
                }
                
                size_t added = frontier_->add_batch(new_tasks);
                
                // Update stats
                {
                    std::lock_guard<std::mutex> lock(stats_mutex_);
                    stats_.links_found += links.size();
                }
                
                if (config_.verbose && added > 0) {
                    log(LogLevel::DEBUG, "Added " + std::to_string(added) + " new URLs from " + task->url);
                }
            }
            
            // Update stats
            {
                std::lock_guard<std::mutex> lock(stats_mutex_);
                stats_.pages_crawled++;
                stats_.bytes_downloaded += response.body.size();
            }
            
            frontier_->mark_complete(task->url);
        } else {
            {
                std::lock_guard<std::mutex> lock(stats_mutex_);
                stats_.pages_failed++;
            }
            
            frontier_->mark_failed(task->url);
            
            if (config_.verbose) {
                log(LogLevel::WARNING, "Failed to crawl: " + task->url + " - " + response.error);
            }
        }
        
        // Call result callback
        if (result_callback_) {
            result_callback_(result);
        }
        
        // Write result to file
        write_result(result);
    }
}

CrawlResult Crawler::process_url(const CrawlTask& task) {
    // This method is not used in the current implementation
    // but could be used for single-threaded processing
    CrawlResult result;
    result.url = task.url;
    return result;
}

bool Crawler::should_crawl(const std::string& url) const {
    if (!UrlParser::is_valid_http_url(url)) {
        return false;
    }
    
    if (!is_domain_allowed(url)) {
        return false;
    }
    
    return true;
}

bool Crawler::is_domain_allowed(const std::string& url) const {
    if (config_.allowed_domains.empty()) {
        // No restriction - only crawl same domain as seed
        return UrlParser::same_domain(url, config_.seed_url);
    }
    
    std::string domain = UrlParser::get_domain(url);
    
    for (const auto& allowed : config_.allowed_domains) {
        if (domain == allowed || 
            (domain.size() > allowed.size() && 
             domain.compare(domain.size() - allowed.size() - 1, allowed.size() + 1, "." + allowed) == 0)) {
            return true;
        }
    }
    
    return false;
}

void Crawler::log(LogLevel level, const std::string& message) const {
    if (!config_.verbose && level == LogLevel::DEBUG) {
        return;
    }
    
    std::string prefix;
    switch (level) {
        case LogLevel::DEBUG:   prefix = "[DEBUG] "; break;
        case LogLevel::INFO:    prefix = "[INFO]  "; break;
        case LogLevel::WARNING: prefix = "[WARN]  "; break;
        case LogLevel::ERROR:   prefix = "[ERROR] "; break;
    }
    
    auto now = std::chrono::system_clock::now();
    auto time = std::chrono::system_clock::to_time_t(now);
    
    std::ostringstream oss;
    oss << std::put_time(std::localtime(&time), "%H:%M:%S") << " " << prefix << message;
    
    std::cout << oss.str() << std::endl;
}

void Crawler::write_result(const CrawlResult& result) {
    if (!output_file_.is_open()) {
        return;
    }
    
    std::lock_guard<std::mutex> lock(output_mutex_);
    
    output_file_ << "URL: " << result.url << "\n";
    output_file_ << "Status: " << result.status_code << "\n";
    output_file_ << "Content-Type: " << result.content_type << "\n";
    output_file_ << "Size: " << result.content_length << " bytes\n";
    output_file_ << "Time: " << result.duration.count() << " ms\n";
    
    if (!result.title.empty()) {
        output_file_ << "Title: " << result.title << "\n";
    }
    
    if (!result.success) {
        output_file_ << "Error: " << result.error_message << "\n";
    }
    
    output_file_ << "Links found: " << result.links.size() << "\n";
    output_file_ << "---\n";
    
    output_file_.flush();
}

} // namespace crawler
