# Multithreaded Web Crawler in C++

A high-performance, multithreaded web crawler implementation in modern C++ (C++17). This project demonstrates advanced C++ concepts including thread pools, RAII resource management, concurrent data structures, and proper HTTP handling using libcurl.

## Table of Contents

1. [Features](#features)
2. [Quick Start](#quick-start)
3. [Building the Project](#building-the-project)
4. [Usage](#usage)
5. [Architecture & Design](#architecture--design)
6. [Key Modules](#key-modules)
7. [Important Code Sections](#important-code-sections)
8. [Building From Scratch: Developer Guide](#building-from-scratch-developer-guide)
9. [Configuration Options](#configuration-options)
10. [Performance Considerations](#performance-considerations)
11. [License](#license)

## Features

- **Multithreaded Architecture**: Configurable thread pool for concurrent page fetching
- **RAII Resource Management**: Automatic cleanup of sockets, file handles, and CURL handles
- **Politeness Controls**: Respects robots.txt and implements request delays per domain
- **URL Normalization**: Proper handling of relative URLs, duplicates, and URL variations
- **Graceful Shutdown**: Signal handling for clean termination
- **Comprehensive Statistics**: Real-time crawl progress and summary reports
- **Configurable Limits**: Control depth, page count, threads, and timeouts

## Quick Start

```bash
# Clone and build
git clone <repository-url>
cd web-crawler
mkdir build && cd build
cmake ..
make

# Run a simple crawl
./webcrawler https://example.com -t 4 -d 2 -p 50 -v
```

## Building the Project

### Prerequisites

- **C++17 compatible compiler** (GCC 7+, Clang 5+, or MSVC 2017+)
- **CMake 3.16 or higher**
- **libcurl development libraries**
- **pthread** (usually included with compiler)

### Installing Dependencies

**Ubuntu/Debian:**
```bash
sudo apt-get update
sudo apt-get install build-essential cmake libcurl4-openssl-dev
```

**Fedora/RHEL:**
```bash
sudo dnf install gcc-c++ cmake libcurl-devel
```

**macOS (with Homebrew):**
```bash
brew install cmake curl
```

**Arch Linux:**
```bash
sudo pacman -S base-devel cmake curl
```

### Build Instructions

```bash
# Create build directory
mkdir build && cd build

# Generate build files
cmake ..

# Build the project
make -j$(nproc)

# Optional: Install to system
sudo make install
```

### Build Options

```bash
# Debug build
cmake -DCMAKE_BUILD_TYPE=Debug ..

# Release build with optimizations
cmake -DCMAKE_BUILD_TYPE=Release ..

# Specify compiler
cmake -DCMAKE_CXX_COMPILER=clang++ ..
```

## Usage

### Basic Usage

```bash
./webcrawler <seed_url> [options]
```

### Options

| Option | Description | Default |
|--------|-------------|---------|
| `-t, --threads <n>` | Number of worker threads | 4 |
| `-d, --depth <n>` | Maximum crawl depth | 3 |
| `-p, --pages <n>` | Maximum pages to crawl | 100 |
| `-o, --output <file>` | Output file | crawl_results.txt |
| `-v, --verbose` | Enable verbose output | false |
| `--no-robots` | Ignore robots.txt | false |
| `--delay <ms>` | Politeness delay (ms) | 1000 |
| `--domain <domain>` | Additional allowed domain | - |
| `-h, --help` | Show help message | - |

### Examples

```bash
# Crawl with 8 threads, depth 5, max 500 pages
./webcrawler https://example.com -t 8 -d 5 -p 500

# Verbose crawl with custom output file
./webcrawler https://news.site.com -v -o news_crawl.txt

# Fast crawl ignoring robots.txt (use responsibly!)
./webcrawler https://example.com --no-robots --delay 100

# Crawl multiple domains
./webcrawler https://blog.example.com --domain example.com --domain cdn.example.com
```

### Output Format

The crawler generates a text file with results:

```
URL: https://example.com/page
Status: 200
Content-Type: text/html; charset=utf-8
Size: 15234 bytes
Time: 156 ms
Title: Example Page Title
Links found: 42
---
```

## Architecture & Design

### High-Level Architecture

```
┌─────────────────────────────────────────────────────────────────┐
│                           main.cpp                               │
│                    (Entry point, CLI parsing)                    │
└─────────────────────────────────┬───────────────────────────────┘
                                  │
                                  ▼
┌─────────────────────────────────────────────────────────────────┐
│                          Crawler                                 │
│              (Orchestrator - coordinates all modules)            │
└───────┬─────────────┬──────────────┬──────────────┬─────────────┘
        │             │              │              │
        ▼             ▼              ▼              ▼
┌───────────┐  ┌───────────┐  ┌───────────┐  ┌───────────────┐
│ThreadPool │  │UrlFrontier│  │ HttpClient│  │ RobotsParser  │
│           │  │           │  │           │  │               │
│• Workers  │  │• URL Queue│  │• libcurl  │  │• robots.txt   │
│• Tasks    │  │• Dedup    │  │• RAII     │  │• Caching      │
│• sync     │  │• Polite   │  │• Timeouts │  │               │
└───────────┘  └───────────┘  └─────┬─────┘  └───────────────┘
                                    │
                                    ▼
                             ┌───────────┐
                             │HtmlParser │
                             │           │
                             │• Links    │
                             │• Titles   │
                             │• Filtering│
                             └───────────┘
                                    │
                                    ▼
                             ┌───────────┐
                             │ UrlParser │
                             │           │
                             │• Parse    │
                             │• Normalize│
                             │• Resolve  │
                             └───────────┘
```

### Design Patterns Used

1. **Facade Pattern**: `Crawler` class provides a simple interface hiding complex internals
2. **RAII (Resource Acquisition Is Initialization)**: `CurlHandle`, `CurlGlobalInit` for resource management
3. **Producer-Consumer**: Worker threads consume URLs from the frontier queue
4. **Thread Pool**: Reusable threads avoid creation/destruction overhead
5. **Strategy Pattern**: Configurable behaviors (politeness, domain filtering)

### Data Flow

```
1. Seed URL added to UrlFrontier
           │
           ▼
2. Worker thread calls frontier.get_next()
           │
           ▼
3. Check robots.txt (RobotsParser)
           │
           ▼
4. Fetch page content (HttpClient)
           │
           ▼
5. Parse HTML, extract links (HtmlParser)
           │
           ▼
6. Resolve relative URLs (UrlParser)
           │
           ▼
7. Filter and add new URLs to frontier
           │
           ▼
8. Record result, update statistics
           │
           ▼
9. Repeat from step 2
```

## Key Modules

### 1. ThreadPool (`thread_pool.hpp/cpp`)

**Purpose**: Manages a pool of worker threads that execute tasks concurrently.

**Key Features**:
- Fixed-size thread pool created at construction
- Task queue protected by mutex
- Condition variable for efficient waiting
- Supports both fire-and-forget and future-based task submission

**Why It Matters**: Avoids the overhead of creating/destroying threads for each task. Threads wait efficiently using condition variables instead of busy-waiting.

### 2. UrlFrontier (`url_frontier.hpp/cpp`)

**Purpose**: Thread-safe queue of URLs to crawl with deduplication and politeness.

**Key Features**:
- O(1) duplicate detection using `unordered_set`
- Per-domain politeness tracking
- Tracks pending, in-progress, and completed URLs
- Condition variable for blocking when empty

**Why It Matters**: Ensures we don't crawl the same URL twice and respects server load by spacing requests to the same domain.

### 3. HttpClient (`http_client.hpp/cpp`)

**Purpose**: HTTP fetching using libcurl with RAII resource management.

**Key Features**:
- `CurlHandle` class wraps CURL* with automatic cleanup
- Configurable timeouts, redirects, user agent
- Extracts response headers and content type
- Move semantics for handle transfer

**Why It Matters**: RAII ensures no resource leaks even if exceptions occur. Each thread has its own client instance for thread safety.

### 4. HtmlParser (`html_parser.hpp/cpp`)

**Purpose**: Extracts links and metadata from HTML content.

**Key Features**:
- Regex-based link extraction
- Handles various HTML quirks
- URL resolution for relative links
- Content filtering (skips images, PDFs, etc.)

**Why It Matters**: Efficiently extracts the data we need without full DOM parsing overhead.

### 5. UrlParser (`url_parser.hpp/cpp`)

**Purpose**: URL parsing, normalization, and resolution.

**Key Features**:
- RFC 3986 compliant parsing
- URL normalization for deduplication
- Relative URL resolution
- URL encoding/decoding

**Why It Matters**: Consistent URL handling ensures proper deduplication and link resolution.

### 6. RobotsParser (`robots_parser.hpp/cpp`)

**Purpose**: Parses and caches robots.txt files.

**Key Features**:
- User-agent matching
- Allow/Disallow rule parsing
- Crawl-delay support
- TTL-based caching

**Why It Matters**: Respecting robots.txt is essential for ethical crawling and avoiding being blocked.

### 7. Crawler (`crawler.hpp/cpp`)

**Purpose**: Main orchestrator that coordinates all components.

**Key Features**:
- Initializes and manages all subsystems
- Spawns worker threads
- Handles graceful shutdown
- Maintains statistics

**Why It Matters**: Single entry point that hides complexity and ensures proper initialization order.

## Important Code Sections

### 1. RAII for CURL Handles

```cpp
// include/http_client.hpp
class CurlHandle {
public:
    CurlHandle() : handle_(nullptr) {
        handle_ = curl_easy_init();
        if (!handle_) {
            throw std::runtime_error("Failed to initialize CURL handle");
        }
    }
    
    ~CurlHandle() {
        if (handle_) {
            curl_easy_cleanup(handle_);
            handle_ = nullptr;
        }
    }
    
    // Move semantics for ownership transfer
    CurlHandle(CurlHandle&& other) noexcept : handle_(other.handle_) {
        other.handle_ = nullptr;
    }
    
private:
    CURL* handle_;
};
```

**Why It's Important**: This pattern ensures the CURL handle is always cleaned up, even if an exception is thrown. The destructor automatically calls `curl_easy_cleanup()`.

### 2. Thread Pool Worker Loop

```cpp
// src/thread_pool.cpp
void ThreadPool::worker_thread() {
    while (true) {
        std::function<void()> task;
        
        {
            std::unique_lock<std::mutex> lock(queue_mutex_);
            
            // Wait for a task or stop signal
            condition_.wait(lock, [this]() {
                return stop_ || !tasks_.empty();
            });
            
            // Exit if stopped and no tasks remain
            if (stop_ && tasks_.empty()) {
                return;
            }
            
            // Get next task
            task = std::move(tasks_.front());
            tasks_.pop();
            ++active_tasks_;
        }
        
        // Execute task outside the lock
        task();
        
        --active_tasks_;
        completion_cv_.notify_all();
    }
}
```

**Why It's Important**: This is the heart of the thread pool. The condition variable allows threads to sleep efficiently instead of polling. The lock is released before executing the task to maximize parallelism.

### 3. URL Deduplication and Politeness

```cpp
// src/url_frontier.cpp
std::optional<CrawlTask> UrlFrontier::get_next(std::chrono::milliseconds timeout) {
    std::unique_lock<std::mutex> lock(mutex_);
    
    while (!pending_.empty()) {
        CrawlTask task = pending_.front();
        pending_.pop();
        
        std::string domain = get_domain(task.url);
        
        if (can_access_domain(domain)) {
            record_domain_access(domain);
            in_progress_.insert(task.url);
            return task;
        } else {
            // Can't access yet due to politeness, requeue
            delayed.push(task);
        }
    }
    // ... wait logic
}

bool UrlFrontier::can_access_domain(const std::string& domain) const {
    auto it = domain_last_access_.find(domain);
    if (it == domain_last_access_.end()) {
        return true;
    }
    
    auto elapsed = std::chrono::steady_clock::now() - it->second;
    return elapsed >= politeness_delay_;
}
```

**Why It's Important**: This ensures we don't hammer a single server with requests. The politeness delay spreads requests over time.

### 4. Graceful Shutdown

```cpp
// src/main.cpp
static std::atomic<Crawler*> g_crawler{nullptr};

void signal_handler(int signal) {
    if (signal == SIGINT || signal == SIGTERM) {
        Crawler* crawler = g_crawler.load();
        if (crawler) {
            crawler->stop();
        }
    }
}

// src/crawler.cpp
void Crawler::stop() {
    stopping_ = true;
    frontier_->stop();  // Unblocks waiting workers
}
```

**Why It's Important**: Allows the crawler to finish current work and save results when interrupted with Ctrl+C.

## Building From Scratch: Developer Guide

This section explains how a developer would approach building a project like this from scratch.

### Phase 1: Planning & Design (Before Writing Code)

#### Step 1: Define Requirements
- What problem are we solving? → Automated web page discovery
- What are the inputs/outputs? → Seed URL → List of discovered URLs
- What constraints exist? → Memory, bandwidth, politeness, legality

#### Step 2: Identify Core Challenges
1. **Concurrency**: Multiple threads fetching pages simultaneously
2. **Deduplication**: Don't visit the same URL twice
3. **Politeness**: Don't overwhelm servers
4. **Resource Management**: Clean up connections, handles, files
5. **URL Handling**: Parse, normalize, resolve relative URLs

#### Step 3: Choose Technologies
- **Language**: C++ for performance and low-level control
- **HTTP Library**: libcurl (mature, well-documented, handles SSL)
- **Threading**: std::thread + synchronization primitives (no external deps)
- **Build System**: CMake (cross-platform, standard)

### Phase 2: Module Design (Architecture Decisions)

#### Decision 1: What modules do we need?

Start by listing the major responsibilities:
```
1. Fetching web pages         → HttpClient
2. Parsing HTML for links     → HtmlParser
3. URL manipulation           → UrlParser
4. Managing URL queue         → UrlFrontier
5. Thread management          → ThreadPool
6. robots.txt handling        → RobotsParser
7. Orchestration              → Crawler
```

#### Decision 2: How do modules communicate?

Choose between:
- **Callbacks**: Flexible but complex (not our choice)
- **Shared queues**: Simple producer-consumer (our choice for URL frontier)
- **Message passing**: More complex, better for distributed systems

#### Decision 3: Threading model?

Options:
- **One thread per connection**: Simple but doesn't scale
- **Thread pool**: Fixed threads, reuse (our choice)
- **Async I/O**: Most efficient but complex

We chose thread pool for balance of simplicity and performance.

### Phase 3: Implementation Order

#### Build Order Rationale

Build from the bottom up - modules with no dependencies first:

```
1. common.hpp          (No deps - just data structures)
2. url_parser          (No deps - pure functions)
3. html_parser         (Depends on url_parser)
4. http_client         (Depends on libcurl only)
5. robots_parser       (Depends on http_client, url_parser)
6. url_frontier        (Depends on url_parser)
7. thread_pool         (No deps - generic utility)
8. crawler             (Depends on everything)
9. main                (Depends on crawler)
```

#### Why This Order?

- **Early testing**: Each module can be tested in isolation
- **Clear dependencies**: Never need to stub out dependencies
- **Incremental progress**: Something works at each step

### Phase 4: Key Implementation Decisions

#### Decision: Thread Pool vs. std::async

**std::async**:
```cpp
std::vector<std::future<Result>> futures;
for (auto& url : urls) {
    futures.push_back(std::async(std::launch::async, fetch, url));
}
```
- Simple to use
- No control over thread count
- May create too many threads

**Thread Pool (our choice)**:
```cpp
ThreadPool pool(4);
for (auto& url : urls) {
    pool.execute([url]() { fetch(url); });
}
```
- Fixed thread count
- More control
- Efficient reuse

#### Decision: URL Deduplication

**Options**:
1. **std::set<string>**: Sorted, log(n) lookup
2. **std::unordered_set<string>**: Hash-based, O(1) lookup (our choice)
3. **Bloom filter**: Probabilistic, memory-efficient

We chose `unordered_set` for O(1) lookup. A bloom filter could be added later for very large crawls.

#### Decision: RAII for Resources

Without RAII:
```cpp
CURL* handle = curl_easy_init();
// ... use handle
// What if exception here? LEAK!
curl_easy_cleanup(handle);  // Might not be called
```

With RAII (our choice):
```cpp
CurlHandle handle;  // Constructor initializes
// ... use handle
// Destructor called automatically, even on exception
```

### Phase 5: Testing Strategy

#### Unit Tests (per module)
```
- UrlParser: Test parsing edge cases
- HtmlParser: Test link extraction with various HTML
- UrlFrontier: Test deduplication, thread safety
- ThreadPool: Test task execution, shutdown
```

#### Integration Tests
```
- Full crawl of test server
- Robots.txt compliance
- Graceful shutdown
```

#### Performance Tests
```
- Thread scalability
- Memory usage over time
- Request throughput
```

### Phase 6: Common Pitfalls to Avoid

1. **Not normalizing URLs**: "example.com/A" vs "example.com/a" treated as different
2. **Forgetting thread safety**: Data races on shared statistics
3. **Not respecting robots.txt**: Getting blocked/banned
4. **No timeout handling**: Hanging on slow servers
5. **Unbounded queues**: Running out of memory
6. **Not handling redirects**: Missing content
7. **Busy-waiting**: Wasting CPU in polling loops

### Phase 7: Extension Points

The architecture supports easy extensions:

1. **Different parsers**: Add JSON/XML parsers for APIs
2. **Persistence**: Save state to resume later
3. **Distributed crawling**: Multiple machines sharing URL frontier
4. **Content storage**: Save pages to disk or database
5. **Custom filters**: Plugin system for URL filtering
6. **Rate limiting**: More sophisticated per-host throttling

## Configuration Options

### CrawlerConfig Structure

```cpp
struct CrawlerConfig {
    std::string seed_url;                      // Starting URL
    size_t max_threads = 4;                    // Worker threads
    size_t max_depth = 3;                      // Max link depth
    size_t max_pages = 100;                    // Max pages to crawl
    std::chrono::milliseconds request_delay{1000};  // Politeness delay
    std::chrono::seconds connection_timeout{30};
    std::chrono::seconds read_timeout{30};
    bool respect_robots_txt = true;
    std::string user_agent = "WebCrawler/1.0";
    std::vector<std::string> allowed_domains;  // Domain whitelist
    std::string output_file = "crawl_results.txt";
    bool verbose = false;
};
```

## Performance Considerations

### Thread Count
- **CPU-bound tasks**: threads ≈ CPU cores
- **I/O-bound tasks (like crawling)**: threads = 2-4× CPU cores
- Recommendation: Start with 4-8, adjust based on network bandwidth

### Memory Usage
- Each URL in frontier: ~100-500 bytes
- Each thread's HTTP buffer: ~10 MB max
- Total: Base + (threads × 10MB) + (URLs × 0.5KB)

### Network Bandwidth
- With 4 threads and 1s delay: ~4 pages/second
- Typical page: 50-200 KB
- Bandwidth: ~200 KB - 1 MB per second

## License

This project is provided for educational purposes. See LICENSE file for details.

---

*Built with modern C++17 • Uses libcurl for HTTP • Thread-safe design*
