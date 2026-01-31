/**
 * @file robots_parser.cpp
 * @brief robots.txt parser implementation
 * 
 * Implements parsing and caching of robots.txt files.
 * 
 * KEY IMPLEMENTATION DETAILS:
 * 
 * 1. Parsing:
 *    Parses robots.txt line by line, extracting User-agent, Disallow,
 *    Allow, and Crawl-delay directives for our user agent.
 * 
 * 2. User-Agent Matching:
 *    First looks for rules matching our exact user agent, then falls
 *    back to wildcard (*) rules.
 * 
 * 3. Path Matching:
 *    Allow/Disallow rules use prefix matching with support for wildcards.
 *    More specific rules take precedence.
 * 
 * 4. Caching:
 *    Caches parsed rules per domain with TTL. Cache is thread-safe.
 */

#include "robots_parser.hpp"
#include "url_parser.hpp"
#include <sstream>
#include <algorithm>
#include <cctype>

namespace crawler {

bool RobotRules::is_allowed(const std::string& path) const {
    if (!loaded) {
        // If we couldn't load robots.txt, assume allowed
        return true;
    }
    
    if (disallow.empty() && allow.empty()) {
        return true;
    }
    
    // Find the most specific matching rule
    std::string best_match_disallow;
    std::string best_match_allow;
    
    for (const auto& pattern : disallow) {
        if (RobotsParser::path_matches(pattern, path)) {
            if (pattern.length() > best_match_disallow.length()) {
                best_match_disallow = pattern;
            }
        }
    }
    
    for (const auto& pattern : allow) {
        if (RobotsParser::path_matches(pattern, path)) {
            if (pattern.length() > best_match_allow.length()) {
                best_match_allow = pattern;
            }
        }
    }
    
    // More specific rule wins
    if (best_match_allow.length() > best_match_disallow.length()) {
        return true;
    }
    if (best_match_disallow.length() > best_match_allow.length()) {
        return false;
    }
    
    // Equal length - allow wins (or no match = allowed)
    return true;
}

RobotsParser::RobotsParser(
    const std::string& user_agent,
    std::chrono::seconds cache_ttl
) : user_agent_(user_agent), cache_ttl_(cache_ttl) {
}

bool RobotsParser::is_allowed(const std::string& url) {
    std::string domain = get_domain_key(url);
    if (domain.empty()) {
        return true;
    }
    
    const RobotRules& rules = get_rules(domain);
    std::string path = get_path(url);
    
    return rules.is_allowed(path);
}

std::chrono::seconds RobotsParser::get_crawl_delay(const std::string& url) {
    std::string domain = get_domain_key(url);
    if (domain.empty()) {
        return std::chrono::seconds(0);
    }
    
    const RobotRules& rules = get_rules(domain);
    return rules.crawl_delay;
}

void RobotsParser::prefetch(const std::string& url) {
    std::string domain = get_domain_key(url);
    if (!domain.empty()) {
        get_rules(domain);
    }
}

void RobotsParser::clear_cache() {
    std::lock_guard<std::mutex> lock(cache_mutex_);
    cache_.clear();
}

size_t RobotsParser::cache_size() const {
    std::lock_guard<std::mutex> lock(cache_mutex_);
    return cache_.size();
}

const RobotRules& RobotsParser::get_rules(const std::string& domain) {
    std::lock_guard<std::mutex> lock(cache_mutex_);
    
    auto it = cache_.find(domain);
    if (it != cache_.end()) {
        // Check if cached rules are still valid
        auto age = std::chrono::steady_clock::now() - it->second.fetch_time;
        if (age < cache_ttl_) {
            return it->second;
        }
    }
    
    // Need to fetch (outside lock would be better, but keeping simple)
    // In production, you'd want async fetching
    RobotRules rules = fetch_rules(domain);
    cache_[domain] = rules;
    
    return cache_[domain];
}

RobotRules RobotsParser::fetch_rules(const std::string& domain) {
    RobotRules rules;
    rules.fetch_time = std::chrono::steady_clock::now();
    
    // Build robots.txt URL
    std::string robots_url = domain + "/robots.txt";
    
    try {
        HttpClient client;
        client.set_user_agent(user_agent_);
        client.set_timeout(10);  // Short timeout for robots.txt
        
        auto response = client.get(robots_url);
        
        if (response.success && response.status_code == 200) {
            rules = parse_robots_txt(response.body);
            rules.fetch_time = std::chrono::steady_clock::now();
        } else {
            // 404 or error - assume everything allowed
            rules.loaded = true;
        }
    } catch (...) {
        // Network error - assume allowed
        rules.loaded = true;
    }
    
    return rules;
}

RobotRules RobotsParser::parse_robots_txt(const std::string& content) {
    RobotRules rules;
    rules.loaded = true;
    
    std::istringstream stream(content);
    std::string line;
    
    bool in_our_section = false;
    bool found_specific = false;
    bool in_wildcard_section = false;
    
    // Temporary storage for wildcard rules
    std::vector<std::string> wildcard_disallow;
    std::vector<std::string> wildcard_allow;
    std::chrono::seconds wildcard_delay{0};
    
    // Lowercase our user agent for comparison
    std::string our_agent = user_agent_;
    std::transform(our_agent.begin(), our_agent.end(), our_agent.begin(), ::tolower);
    
    while (std::getline(stream, line)) {
        // Remove comments
        size_t comment_pos = line.find('#');
        if (comment_pos != std::string::npos) {
            line = line.substr(0, comment_pos);
        }
        
        // Trim whitespace
        size_t start = line.find_first_not_of(" \t\r");
        size_t end = line.find_last_not_of(" \t\r");
        if (start == std::string::npos) {
            continue;  // Empty line
        }
        line = line.substr(start, end - start + 1);
        
        // Parse directive
        size_t colon_pos = line.find(':');
        if (colon_pos == std::string::npos) {
            continue;
        }
        
        std::string directive = line.substr(0, colon_pos);
        std::string value = line.substr(colon_pos + 1);
        
        // Trim directive and value
        start = directive.find_first_not_of(" \t");
        end = directive.find_last_not_of(" \t");
        if (start != std::string::npos) {
            directive = directive.substr(start, end - start + 1);
        }
        
        start = value.find_first_not_of(" \t");
        end = value.find_last_not_of(" \t");
        if (start != std::string::npos) {
            value = value.substr(start, end - start + 1);
        }
        
        // Lowercase directive for comparison
        std::transform(directive.begin(), directive.end(), directive.begin(), ::tolower);
        
        if (directive == "user-agent") {
            std::string agent = value;
            std::transform(agent.begin(), agent.end(), agent.begin(), ::tolower);
            
            if (agent == "*") {
                in_wildcard_section = true;
                in_our_section = false;
            } else if (our_agent.find(agent) != std::string::npos ||
                       agent.find(our_agent) != std::string::npos) {
                in_our_section = true;
                found_specific = true;
                in_wildcard_section = false;
            } else {
                in_our_section = false;
                in_wildcard_section = false;
            }
        } else if (directive == "disallow") {
            if (in_our_section) {
                if (!value.empty()) {
                    rules.disallow.push_back(value);
                }
            } else if (in_wildcard_section && !found_specific) {
                if (!value.empty()) {
                    wildcard_disallow.push_back(value);
                }
            }
        } else if (directive == "allow") {
            if (in_our_section) {
                rules.allow.push_back(value);
            } else if (in_wildcard_section && !found_specific) {
                wildcard_allow.push_back(value);
            }
        } else if (directive == "crawl-delay") {
            try {
                int delay = std::stoi(value);
                if (in_our_section) {
                    rules.crawl_delay = std::chrono::seconds(delay);
                } else if (in_wildcard_section && !found_specific) {
                    wildcard_delay = std::chrono::seconds(delay);
                }
            } catch (...) {
                // Invalid delay, ignore
            }
        } else if (directive == "sitemap") {
            rules.sitemaps.push_back(value);
        }
    }
    
    // If no specific rules found, use wildcard rules
    if (!found_specific) {
        rules.disallow = std::move(wildcard_disallow);
        rules.allow = std::move(wildcard_allow);
        rules.crawl_delay = wildcard_delay;
    }
    
    return rules;
}

std::string RobotsParser::get_domain_key(const std::string& url) {
    auto parsed = UrlParser::parse(url);
    if (!parsed) {
        return "";
    }
    return parsed->origin();
}

std::string RobotsParser::get_path(const std::string& url) {
    auto parsed = UrlParser::parse(url);
    if (!parsed) {
        return "/";
    }
    
    std::string path = parsed->path;
    if (!parsed->query.empty()) {
        path += "?" + parsed->query;
    }
    
    return path.empty() ? "/" : path;
}

bool RobotsParser::path_matches(const std::string& pattern, const std::string& path) {
    if (pattern.empty()) {
        return false;
    }
    
    // Simple prefix matching with * and $ wildcards
    size_t pi = 0, ti = 0;
    
    while (pi < pattern.length()) {
        if (pattern[pi] == '*') {
            // Match any characters
            ++pi;
            if (pi >= pattern.length()) {
                return true;  // Trailing * matches everything
            }
            
            // Find next literal character in pattern
            char next = pattern[pi];
            while (ti < path.length() && path[ti] != next) {
                ++ti;
            }
        } else if (pattern[pi] == '$' && pi == pattern.length() - 1) {
            // End anchor
            return ti == path.length();
        } else {
            // Literal match
            if (ti >= path.length() || pattern[pi] != path[ti]) {
                return false;
            }
            ++pi;
            ++ti;
        }
    }
    
    // Pattern exhausted - it's a prefix match
    return true;
}

} // namespace crawler
