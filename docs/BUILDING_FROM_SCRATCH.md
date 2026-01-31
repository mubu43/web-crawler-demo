# Building from Scratch: A Developer's Complete Guide

This document provides a detailed walkthrough of how to approach building a multithreaded web crawler from scratch. It's intended for developers who want to understand the thought process, not just the code.

## Part 1: Understanding the Problem

### What is a Web Crawler?

A web crawler (also called a spider or bot) is a program that:
1. Starts with one or more "seed" URLs
2. Downloads the content of those URLs
3. Extracts links from the downloaded content
4. Adds new links to a queue
5. Repeats the process

### Why is it Challenging?

Web crawling seems simple but involves many non-trivial problems:

| Challenge | Description |
|-----------|-------------|
| **Scale** | The web is massive; you need efficient data structures |
| **Concurrency** | Sequential crawling is too slow; you need parallelism |
| **Politeness** | Servers can get overwhelmed; you need rate limiting |
| **Duplicates** | Same URL can appear many times; need deduplication |
| **URL Variations** | "example.com/A" vs "EXAMPLE.COM/a" - same or different? |
| **Infinite Loops** | A→B→C→A - need to detect cycles |
| **Resource Leaks** | Open sockets, file handles can accumulate |
| **Error Handling** | Network failures, malformed HTML, timeouts |

## Part 2: System Design

### Step 1: Define the Scope

Before coding, answer these questions:

**What will the crawler do?**
- Map a section of the web starting from a seed URL
- Record URLs, titles, and link relationships
- Output results to a file

**What won't it do?**
- Full-text indexing (that's a search engine)
- JavaScript rendering (would need a browser engine)
- Distributed crawling (single-machine only)

**What are the constraints?**
- Stay within allowed domains
- Respect robots.txt
- Don't exceed configurable resource limits

### Step 2: Identify Components

Break down the system into logical components:

```
┌──────────────────────────────────────────────────────────────┐
│                        CRAWLER SYSTEM                         │
├──────────────────────────────────────────────────────────────┤
│                                                              │
│  ┌─────────────┐     ┌─────────────┐     ┌─────────────┐   │
│  │   INPUT     │     │  PROCESSING │     │   OUTPUT    │   │
│  │             │     │             │     │             │   │
│  │ • Seed URL  │────▶│ • Fetch     │────▶│ • Results   │   │
│  │ • Config    │     │ • Parse     │     │ • Stats     │   │
│  │ • CLI args  │     │ • Queue     │     │ • Logs      │   │
│  └─────────────┘     └─────────────┘     └─────────────┘   │
│                              │                              │
│                              ▼                              │
│                    ┌─────────────────┐                     │
│                    │   COORDINATION  │                     │
│                    │                 │                     │
│                    │ • Thread pool   │                     │
│                    │ • URL frontier  │                     │
│                    │ • Rate limiter  │                     │
│                    └─────────────────┘                     │
│                                                              │
└──────────────────────────────────────────────────────────────┘
```

### Step 3: Component Responsibilities

Define clear responsibilities for each component:

| Component | Responsibility | Dependencies |
|-----------|----------------|--------------|
| **UrlParser** | Parse, normalize, resolve URLs | None |
| **HtmlParser** | Extract links from HTML | UrlParser |
| **HttpClient** | Fetch web pages | libcurl |
| **RobotsParser** | Parse robots.txt, check permissions | HttpClient, UrlParser |
| **UrlFrontier** | Manage URL queue with deduplication | UrlParser |
| **ThreadPool** | Execute tasks concurrently | None |
| **Crawler** | Orchestrate all components | All above |

### Step 4: Data Flow Design

Map out how data flows through the system:

```
Seed URL
    │
    ▼
┌───────────────────┐
│   URL Frontier    │ ◄──────────────────────────┐
│   (Queue + Set)   │                            │
└─────────┬─────────┘                            │
          │                                       │
          ▼                                       │
┌───────────────────┐                            │
│   Worker Thread   │──── N threads in pool ────│
└─────────┬─────────┘                            │
          │                                       │
          ▼                                       │
┌───────────────────┐                            │
│  Robots Check     │ Is URL allowed?            │
└─────────┬─────────┘                            │
          │ Yes                                   │
          ▼                                       │
┌───────────────────┐                            │
│   HTTP Fetch      │                            │
└─────────┬─────────┘                            │
          │                                       │
          ▼                                       │
┌───────────────────┐                            │
│   Parse HTML      │                            │
└─────────┬─────────┘                            │
          │                                       │
          ▼                                       │
┌───────────────────┐                            │
│ Extract & Resolve │────── New URLs ────────────┘
│      Links        │
└─────────┬─────────┘
          │
          ▼
┌───────────────────┐
│  Record Results   │
└───────────────────┘
```

## Part 3: Detailed Design Decisions

### Decision 1: How to Handle Concurrency

**Option A: One Thread Per URL**
```cpp
for (auto& url : urls) {
    std::thread t([url]() { process(url); });
    threads.push_back(std::move(t));
}
```
- ❌ Creates potentially thousands of threads
- ❌ High memory overhead per thread (~1MB stack)
- ❌ Thread creation is expensive

**Option B: std::async**
```cpp
for (auto& url : urls) {
    futures.push_back(std::async(std::launch::async, process, url));
}
```
- ✓ Simple API
- ❌ No control over thread count
- ❌ Implementation-dependent behavior

**Option C: Thread Pool (Our Choice)**
```cpp
ThreadPool pool(4);
for (auto& url : urls) {
    pool.submit([url]() { process(url); });
}
```
- ✓ Fixed, controlled thread count
- ✓ Efficient thread reuse
- ✓ Full control over scheduling

### Decision 2: Thread Pool Internals

The thread pool needs three key mechanisms:

**1. Task Queue**
```cpp
std::queue<std::function<void()>> tasks_;
std::mutex queue_mutex_;  // Protects the queue
```

**2. Worker Notification**
```cpp
std::condition_variable condition_;  // Wakes workers when tasks arrive
```

**3. Shutdown Coordination**
```cpp
std::atomic<bool> stop_{false};  // Signal workers to exit
```

**Why Condition Variables?**

Without condition variables, workers would have to poll:
```cpp
// BAD: Busy waiting wastes CPU
while (!stop_) {
    if (!tasks_.empty()) {
        // process task
    }
    std::this_thread::sleep_for(10ms);  // Still wasteful
}
```

With condition variables:
```cpp
// GOOD: Efficient waiting
while (!stop_) {
    std::unique_lock<std::mutex> lock(mutex_);
    condition_.wait(lock, []{ return !tasks_.empty() || stop_; });
    // Process task...
}
```

### Decision 3: URL Deduplication

**Option A: std::set (Balanced Tree)**
- Lookup: O(log n)
- Ordered (not needed for us)
- Memory: ~24 bytes overhead per element

**Option B: std::unordered_set (Hash Table) - Our Choice**
- Lookup: O(1) average
- Unordered (fine for us)
- Memory: ~8 bytes overhead per element
- Need good hash function

**URL Normalization**

Before deduplication, URLs must be normalized:
```
http://Example.COM:80/path?a=1  →  http://example.com/path?a=1
```

Normalization steps:
1. Lowercase scheme and host
2. Remove default ports (80 for HTTP, 443 for HTTPS)
3. Remove fragments (#section)
4. Normalize path (remove /../ segments)
5. Sort query parameters (optional)

### Decision 4: Resource Management (RAII)

**The Problem**

Resources that must be released:
- CURL handles (curl_easy_cleanup)
- File handles (fclose)
- Allocated memory (delete)
- Mutex locks (unlock)

Manual management is error-prone:
```cpp
CURL* handle = curl_easy_init();
// What if an exception is thrown here?
process(handle);
curl_easy_cleanup(handle);  // May never be called!
```

**RAII Solution**

Wrap resources in objects whose destructors release them:
```cpp
class CurlHandle {
    CURL* handle_;
public:
    CurlHandle() : handle_(curl_easy_init()) {
        if (!handle_) throw std::runtime_error("curl init failed");
    }
    ~CurlHandle() {
        if (handle_) curl_easy_cleanup(handle_);
    }
    CURL* get() { return handle_; }
};
```

Now usage is safe:
```cpp
void fetch() {
    CurlHandle handle;  // Acquired here
    // Even if exception thrown...
    process(handle.get());
}  // Released here automatically!
```

### Decision 5: Politeness Implementation

**Per-Domain Rate Limiting**

Track last access time for each domain:
```cpp
std::unordered_map<std::string, std::chrono::steady_clock::time_point> 
    domain_last_access_;

bool can_access_domain(const std::string& domain) {
    auto it = domain_last_access_.find(domain);
    if (it == domain_last_access_.end()) return true;
    
    auto elapsed = std::chrono::steady_clock::now() - it->second;
    return elapsed >= politeness_delay_;
}
```

**Robots.txt Compliance**

1. Before crawling any URL, fetch `/robots.txt`
2. Parse User-agent, Allow, Disallow directives
3. Cache the rules (with TTL)
4. Check each URL against the rules

```
User-agent: *
Disallow: /private/
Disallow: /api/
Allow: /api/public/
Crawl-delay: 2
```

## Part 4: Implementation Strategy

### Phase 1: Foundation (Week 1)

Build modules with no dependencies first:

**Day 1-2: URL Parser**
```cpp
// Test cases to implement:
parse("http://example.com/path")
  → {scheme: "http", host: "example.com", path: "/path"}

normalize("HTTP://EXAMPLE.COM:80/PATH/../other")
  → "http://example.com/other"

resolve("http://example.com/a/b", "../c")
  → "http://example.com/c"
```

**Day 3: HTML Parser**
```cpp
// Test cases:
extract_links("<a href='/page'>link</a>", "http://ex.com/")
  → ["http://ex.com/page"]

extract_title("<title>Hello World</title>")
  → "Hello World"
```

**Day 4-5: HTTP Client**
```cpp
// RAII wrapper for CURL
// Basic GET requests
// Timeout handling
// Error reporting
```

### Phase 2: Core Components (Week 2)

**Day 1-2: Thread Pool**
```cpp
// Submit tasks
// Wait for completion
// Graceful shutdown
```

**Day 3-4: URL Frontier**
```cpp
// Thread-safe queue
// Deduplication
// Politeness delays
```

**Day 5: Robots Parser**
```cpp
// Parse robots.txt
// Rule matching
// Caching
```

### Phase 3: Integration (Week 3)

**Day 1-2: Crawler Orchestrator**
```cpp
// Wire all components
// Worker loop
// Statistics tracking
```

**Day 3: CLI & Main**
```cpp
// Argument parsing
// Signal handling
// Output formatting
```

**Day 4-5: Testing & Polish**
```cpp
// End-to-end tests
// Edge cases
// Documentation
```

## Part 5: Common Mistakes & How to Avoid Them

### Mistake 1: Data Races

**Wrong:**
```cpp
// Two threads accessing stats without synchronization
void worker() {
    // ...
    stats.pages_crawled++;  // RACE CONDITION!
}
```

**Right:**
```cpp
void worker() {
    // ...
    {
        std::lock_guard<std::mutex> lock(stats_mutex_);
        stats.pages_crawled++;
    }
}
// Or use std::atomic for simple counters
```

### Mistake 2: Deadlocks

**Wrong:**
```cpp
// Thread A: lock(mutex1); lock(mutex2);
// Thread B: lock(mutex2); lock(mutex1);
// = DEADLOCK!
```

**Right:**
- Always acquire locks in the same order
- Use `std::lock()` to acquire multiple locks atomically
- Keep lock durations short

### Mistake 3: Not Normalizing URLs

**Wrong:**
```cpp
set.insert(url);  // "http://a.com/B" and "http://A.COM/b" stored separately
```

**Right:**
```cpp
set.insert(normalize(url));  // Both become "http://a.com/b"
```

### Mistake 4: Unbounded Queues

**Wrong:**
```cpp
while (running) {
    for (auto& link : discovered_links) {
        queue.push(link);  // Queue grows without limit!
    }
}
```

**Right:**
```cpp
if (queue.size() < max_queue_size) {
    queue.push(link);
}
```

### Mistake 5: Ignoring Error Codes

**Wrong:**
```cpp
curl_easy_perform(handle);  // Return value ignored
process(response);          // May be garbage
```

**Right:**
```cpp
CURLcode res = curl_easy_perform(handle);
if (res != CURLE_OK) {
    log_error(curl_easy_strerror(res));
    return failure_result;
}
```

## Part 6: Testing Strategy

### Unit Tests

Each module should have unit tests:

```cpp
// url_parser_test.cpp
TEST(UrlParser, ParsesCompleteUrl) {
    auto result = UrlParser::parse("https://user:pass@host.com:8080/path?q=1#frag");
    EXPECT_EQ(result->scheme, "https");
    EXPECT_EQ(result->host, "host.com");
    EXPECT_EQ(result->port, 8080);
    // ...
}

TEST(UrlParser, NormalizesUrl) {
    EXPECT_EQ(UrlParser::normalize("HTTP://EXAMPLE.COM:80/A/../b"),
              "http://example.com/b");
}

TEST(UrlParser, ResolvesRelativeUrl) {
    EXPECT_EQ(UrlParser::resolve("http://ex.com/a/b", "../c"),
              "http://ex.com/c");
}
```

### Integration Tests

Test components working together:

```cpp
TEST(Crawler, CrawlsSeededDomain) {
    // Start a local test HTTP server
    TestServer server;
    server.addPage("/", "<a href='/page1'>link</a>");
    server.addPage("/page1", "<a href='/page2'>link</a>");
    
    CrawlerConfig config;
    config.seed_url = server.url();
    config.max_pages = 10;
    
    Crawler crawler(config);
    crawler.start();
    crawler.wait();
    
    auto stats = crawler.get_stats();
    EXPECT_GE(stats.pages_crawled, 2);
}
```

### Stress Tests

Test under load:

```cpp
TEST(ThreadPool, HandlesHighLoad) {
    ThreadPool pool(8);
    std::atomic<int> counter{0};
    
    for (int i = 0; i < 10000; ++i) {
        pool.submit([&counter]() {
            counter++;
        });
    }
    
    pool.wait_all();
    EXPECT_EQ(counter, 10000);
}
```

## Part 7: Future Enhancements

Once the basic crawler works, consider these improvements:

### 1. Persistence
Save state to resume after crashes:
```cpp
void save_state() {
    std::ofstream file("crawler_state.json");
    file << "{ \"completed\": [" << join(completed_urls) << "], "
         << "\"pending\": [" << join(pending_urls) << "] }";
}
```

### 2. Distributed Crawling
Multiple machines sharing work:
```
Machine 1: Crawls domains A-M
Machine 2: Crawls domains N-Z
Shared Redis: URL frontier
```

### 3. JavaScript Rendering
For SPAs that need JS execution:
```cpp
// Use headless Chrome or Playwright
std::string render(const std::string& url) {
    return execute("chromium --headless --dump-dom " + url);
}
```

### 4. Content Extraction
Extract structured data:
```cpp
struct Article {
    std::string title;
    std::string author;
    std::string content;
    std::chrono::time_point published;
};
```

### 5. Prioritization
Smarter URL ordering:
```cpp
float priority(const std::string& url) {
    float score = 1.0;
    if (url.find("/news/") != npos) score += 0.5;
    if (url.find("2024") != npos) score += 0.3;  // Recent content
    return score;
}
```

## Conclusion

Building a web crawler teaches many important software engineering concepts:

1. **Concurrency**: Thread pools, mutexes, condition variables
2. **Resource Management**: RAII pattern for leak-free code
3. **Data Structures**: Hash sets for O(1) deduplication
4. **Network Programming**: HTTP, timeouts, error handling
5. **API Design**: Clean interfaces between modules
6. **Testing**: Unit, integration, and stress testing

Start simple, add complexity incrementally, and always keep the code testable!
