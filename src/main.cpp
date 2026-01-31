/**
 * @file main.cpp
 * @brief Entry point for the web crawler application
 * 
 * This file contains the main function that parses command-line arguments,
 * configures the crawler, and runs it.
 * 
 * Usage:
 *   webcrawler <seed_url> [options]
 * 
 * Options:
 *   -t, --threads <n>     Number of worker threads (default: 4)
 *   -d, --depth <n>       Maximum crawl depth (default: 3)
 *   -p, --pages <n>       Maximum pages to crawl (default: 100)
 *   -o, --output <file>   Output file (default: crawl_results.txt)
 *   -v, --verbose         Enable verbose output
 *   --no-robots           Ignore robots.txt
 *   --delay <ms>          Politeness delay in milliseconds (default: 1000)
 *   -h, --help            Show help message
 */

#include "crawler.hpp"
#include "http_client.hpp"
#include <iostream>
#include <string>
#include <vector>
#include <csignal>
#include <atomic>
#include <cstdlib>

using namespace crawler;

// Global pointer for signal handler
static std::atomic<Crawler*> g_crawler{nullptr};

/**
 * @brief Signal handler for graceful shutdown
 */
void signal_handler(int signal) {
    if (signal == SIGINT || signal == SIGTERM) {
        std::cout << "\nReceived shutdown signal...\n";
        Crawler* crawler = g_crawler.load();
        if (crawler) {
            crawler->stop();
        }
    }
}

/**
 * @brief Print usage information
 */
void print_usage(const char* program_name) {
    std::cout << "Usage: " << program_name << " <seed_url> [options]\n\n"
              << "Options:\n"
              << "  -t, --threads <n>     Number of worker threads (default: 4)\n"
              << "  -d, --depth <n>       Maximum crawl depth (default: 3)\n"
              << "  -p, --pages <n>       Maximum pages to crawl (default: 100)\n"
              << "  -o, --output <file>   Output file (default: crawl_results.txt)\n"
              << "  -v, --verbose         Enable verbose output\n"
              << "  --no-robots           Ignore robots.txt\n"
              << "  --delay <ms>          Politeness delay in milliseconds (default: 1000)\n"
              << "  --domain <domain>     Additional domain to allow (can be repeated)\n"
              << "  -h, --help            Show this help message\n\n"
              << "Example:\n"
              << "  " << program_name << " https://example.com -t 8 -d 5 -p 500 -v\n";
}

/**
 * @brief Parse command line arguments
 */
bool parse_args(int argc, char* argv[], CrawlerConfig& config) {
    if (argc < 2) {
        std::cerr << "Error: Missing seed URL\n\n";
        print_usage(argv[0]);
        return false;
    }
    
    std::vector<std::string> args(argv + 1, argv + argc);
    
    for (size_t i = 0; i < args.size(); ++i) {
        const std::string& arg = args[i];
        
        if (arg == "-h" || arg == "--help") {
            print_usage(argv[0]);
            std::exit(0);
        } else if (arg == "-t" || arg == "--threads") {
            if (++i >= args.size()) {
                std::cerr << "Error: --threads requires an argument\n";
                return false;
            }
            config.max_threads = std::stoul(args[i]);
        } else if (arg == "-d" || arg == "--depth") {
            if (++i >= args.size()) {
                std::cerr << "Error: --depth requires an argument\n";
                return false;
            }
            config.max_depth = std::stoul(args[i]);
        } else if (arg == "-p" || arg == "--pages") {
            if (++i >= args.size()) {
                std::cerr << "Error: --pages requires an argument\n";
                return false;
            }
            config.max_pages = std::stoul(args[i]);
        } else if (arg == "-o" || arg == "--output") {
            if (++i >= args.size()) {
                std::cerr << "Error: --output requires an argument\n";
                return false;
            }
            config.output_file = args[i];
        } else if (arg == "-v" || arg == "--verbose") {
            config.verbose = true;
        } else if (arg == "--no-robots") {
            config.respect_robots_txt = false;
        } else if (arg == "--delay") {
            if (++i >= args.size()) {
                std::cerr << "Error: --delay requires an argument\n";
                return false;
            }
            config.request_delay = std::chrono::milliseconds(std::stoul(args[i]));
        } else if (arg == "--domain") {
            if (++i >= args.size()) {
                std::cerr << "Error: --domain requires an argument\n";
                return false;
            }
            config.allowed_domains.push_back(args[i]);
        } else if (arg[0] == '-') {
            std::cerr << "Error: Unknown option: " << arg << "\n";
            return false;
        } else if (config.seed_url.empty()) {
            config.seed_url = arg;
        } else {
            std::cerr << "Error: Unexpected argument: " << arg << "\n";
            return false;
        }
    }
    
    if (config.seed_url.empty()) {
        std::cerr << "Error: Missing seed URL\n";
        return false;
    }
    
    // Validate seed URL
    if (config.seed_url.find("://") == std::string::npos) {
        // Add https:// if no scheme specified
        config.seed_url = "https://" + config.seed_url;
    }
    
    return true;
}

int main(int argc, char* argv[]) {
    // Initialize curl globally (RAII)
    CurlGlobalInit curl_init;
    
    // Parse command line arguments
    CrawlerConfig config;
    if (!parse_args(argc, argv, config)) {
        return 1;
    }
    
    // Set up signal handlers
    std::signal(SIGINT, signal_handler);
    std::signal(SIGTERM, signal_handler);
    
    try {
        // Create and configure crawler
        Crawler crawler(config);
        g_crawler = &crawler;
        
        // Set up result callback for live output
        if (config.verbose) {
            crawler.set_result_callback([](const CrawlResult& result) {
                if (result.success) {
                    std::cout << "  ✓ " << result.url;
                    if (!result.title.empty()) {
                        std::cout << " - \"" << result.title << "\"";
                    }
                    std::cout << " (" << result.links.size() << " links)\n";
                } else {
                    std::cout << "  ✗ " << result.url << " - " << result.error_message << "\n";
                }
            });
        }
        
        // Start crawling
        crawler.start();
        
        // Wait for completion
        crawler.wait();
        
        g_crawler = nullptr;
        
        // Print summary
        auto stats = crawler.get_stats();
        std::cout << "\n=== Crawl Summary ===\n";
        std::cout << "Pages crawled: " << stats.pages_crawled << "\n";
        std::cout << "Pages failed:  " << stats.pages_failed << "\n";
        std::cout << "Links found:   " << stats.links_found << "\n";
        std::cout << "Data received: " << (stats.bytes_downloaded / 1024) << " KB\n";
        std::cout << "Time elapsed:  " << (stats.elapsed().count() / 1000.0) << " seconds\n";
        std::cout << "Results saved to: " << config.output_file << "\n";
        
    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << std::endl;
        return 1;
    }
    
    return 0;
}
