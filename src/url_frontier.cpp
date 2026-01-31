/**
 * @file url_frontier.cpp
 * @brief URL frontier implementation
 * 
 * Implements the thread-safe URL queue with deduplication and politeness.
 * 
 * KEY IMPLEMENTATION DETAILS:
 * 
 * 1. Deduplication:
 *    Uses std::unordered_set with normalized URLs as keys for O(1) lookup.
 *    URLs are normalized before checking to handle equivalent URLs.
 * 
 * 2. Politeness:
 *    Tracks last access time per domain. get_next() skips URLs whose
 *    domain was accessed too recently, re-queuing them for later.
 * 
 * 3. Thread Safety:
 *    All operations are protected by mutex. Condition variable allows
 *    efficient blocking when queue is empty.
 * 
 * 4. Completion Detection:
 *    Tracks in-progress URLs separately to correctly detect when all
 *    work is done (queue empty AND nothing being processed).
 */

#include "url_frontier.hpp"
#include "url_parser.hpp"
#include <algorithm>

namespace crawler {

UrlFrontier::UrlFrontier(std::chrono::milliseconds politeness_delay)
    : politeness_delay_(politeness_delay) {
}

bool UrlFrontier::add(const CrawlTask& task) {
    std::string normalized = normalize_url(task.url);
    if (normalized.empty()) {
        return false;
    }
    
    std::lock_guard<std::mutex> lock(mutex_);
    
    // Check max URLs
    if (max_urls_ > 0 && seen_.size() >= max_urls_) {
        return false;
    }
    
    // Check if already seen
    if (seen_.find(normalized) != seen_.end()) {
        return false;
    }
    
    // Add to seen set and queue
    seen_.insert(normalized);
    
    CrawlTask normalized_task = task;
    normalized_task.url = normalized;
    pending_.push(normalized_task);
    
    cv_.notify_one();
    return true;
}

size_t UrlFrontier::add_batch(const std::vector<CrawlTask>& tasks) {
    std::lock_guard<std::mutex> lock(mutex_);
    
    size_t added = 0;
    
    for (const auto& task : tasks) {
        std::string normalized = normalize_url(task.url);
        if (normalized.empty()) {
            continue;
        }
        
        // Check max URLs
        if (max_urls_ > 0 && seen_.size() >= max_urls_) {
            break;
        }
        
        // Check if already seen
        if (seen_.find(normalized) != seen_.end()) {
            continue;
        }
        
        seen_.insert(normalized);
        
        CrawlTask normalized_task = task;
        normalized_task.url = normalized;
        pending_.push(normalized_task);
        
        ++added;
    }
    
    if (added > 0) {
        cv_.notify_all();
    }
    
    return added;
}

std::optional<CrawlTask> UrlFrontier::get_next(std::chrono::milliseconds timeout) {
    std::unique_lock<std::mutex> lock(mutex_);
    
    auto deadline = std::chrono::steady_clock::now() + timeout;
    
    while (true) {
        if (stopped_) {
            return std::nullopt;
        }
        
        if (pending_.empty()) {
            // Wait for new URLs or stop signal
            if (cv_.wait_until(lock, deadline) == std::cv_status::timeout) {
                return std::nullopt;
            }
            continue;
        }
        
        // Try to find a URL we can access (politeness)
        std::queue<CrawlTask> delayed;
        std::optional<CrawlTask> result;
        
        while (!pending_.empty()) {
            CrawlTask task = pending_.front();
            pending_.pop();
            
            std::string domain = get_domain(task.url);
            
            if (can_access_domain(domain)) {
                // Found one we can use
                record_domain_access(domain);
                in_progress_.insert(task.url);
                result = task;
                break;
            } else {
                // Can't access yet, save for later
                delayed.push(task);
            }
        }
        
        // Put delayed URLs back
        while (!delayed.empty()) {
            pending_.push(delayed.front());
            delayed.pop();
        }
        
        if (result) {
            return result;
        }
        
        // All URLs are delayed due to politeness, wait a bit
        auto wait_time = std::min(
            std::chrono::milliseconds(100),
            std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now())
        );
        
        if (wait_time.count() <= 0) {
            return std::nullopt;
        }
        
        cv_.wait_for(lock, wait_time);
    }
}

void UrlFrontier::mark_complete(const std::string& url) {
    std::string normalized = normalize_url(url);
    
    std::lock_guard<std::mutex> lock(mutex_);
    in_progress_.erase(normalized);
    completed_.insert(normalized);
}

void UrlFrontier::mark_failed(const std::string& url) {
    std::string normalized = normalize_url(url);
    
    std::lock_guard<std::mutex> lock(mutex_);
    in_progress_.erase(normalized);
    failed_.insert(normalized);
}

bool UrlFrontier::has_seen(const std::string& url) const {
    std::string normalized = normalize_url(url);
    
    std::lock_guard<std::mutex> lock(mutex_);
    return seen_.find(normalized) != seen_.end();
}

bool UrlFrontier::is_complete() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return pending_.empty() && in_progress_.empty();
}

size_t UrlFrontier::pending_count() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return pending_.size();
}

size_t UrlFrontier::completed_count() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return completed_.size();
}

size_t UrlFrontier::failed_count() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return failed_.size();
}

size_t UrlFrontier::seen_count() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return seen_.size();
}

size_t UrlFrontier::in_progress_count() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return in_progress_.size();
}

void UrlFrontier::stop() {
    std::lock_guard<std::mutex> lock(mutex_);
    stopped_ = true;
    cv_.notify_all();
}

void UrlFrontier::clear() {
    std::lock_guard<std::mutex> lock(mutex_);
    
    // Clear queue
    std::queue<CrawlTask> empty;
    std::swap(pending_, empty);
    
    seen_.clear();
    completed_.clear();
    failed_.clear();
    in_progress_.clear();
    domain_last_access_.clear();
    stopped_ = false;
}

void UrlFrontier::set_max_urls(size_t max) {
    std::lock_guard<std::mutex> lock(mutex_);
    max_urls_ = max;
}

void UrlFrontier::set_politeness_delay(std::chrono::milliseconds delay) {
    std::lock_guard<std::mutex> lock(mutex_);
    politeness_delay_ = delay;
}

std::string UrlFrontier::get_domain(const std::string& url) {
    return UrlParser::get_domain(url);
}

bool UrlFrontier::can_access_domain(const std::string& domain) const {
    if (politeness_delay_.count() == 0) {
        return true;
    }
    
    auto it = domain_last_access_.find(domain);
    if (it == domain_last_access_.end()) {
        return true;
    }
    
    auto elapsed = std::chrono::steady_clock::now() - it->second;
    return elapsed >= politeness_delay_;
}

void UrlFrontier::record_domain_access(const std::string& domain) {
    domain_last_access_[domain] = std::chrono::steady_clock::now();
}

std::string UrlFrontier::normalize_url(const std::string& url) {
    return UrlParser::normalize(url);
}

} // namespace crawler
