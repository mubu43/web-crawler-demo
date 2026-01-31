/**
 * @file html_parser.cpp
 * @brief HTML parsing implementation for link extraction
 * 
 * Implements HTML parsing using regular expressions. While not as robust
 * as a full DOM parser, this approach is sufficient for extracting links
 * and basic metadata from HTML pages.
 * 
 * KEY IMPLEMENTATION DETAILS:
 * 
 * 1. Link Extraction:
 *    Uses regex to find <a href="..."> tags and extract href values.
 *    Handles various HTML quirks like single/double quotes, no quotes, etc.
 * 
 * 2. URL Resolution:
 *    Extracted links are resolved against the page's base URL (from <base>
 *    tag or the page URL itself) to produce absolute URLs.
 * 
 * 3. Filtering:
 *    Filters out non-HTTP links (javascript:, mailto:, etc.) and
 *    validates URLs before returning them.
 */

#include "html_parser.hpp"
#include "url_parser.hpp"
#include <regex>
#include <algorithm>
#include <cctype>

namespace crawler {

PageInfo HtmlParser::parse(const std::string& html, const std::string& base_url) {
    PageInfo info;
    
    // Find base href
    info.base_url = find_base_href(html);
    if (info.base_url.empty()) {
        info.base_url = base_url;
    }
    
    // Extract title
    info.title = extract_title(html);
    
    // Check meta robots
    auto [noindex, nofollow] = check_meta_robots(html);
    info.noindex = noindex;
    info.nofollow = nofollow;
    
    // Find canonical URL
    std::regex canonical_regex(
        R"(<link[^>]+rel\s*=\s*[\"']?\s*canonical[\"']?[^>]*>)",
        std::regex::icase
    );
    std::smatch match;
    if (std::regex_search(html, match, canonical_regex)) {
        info.canonical_url = extract_attribute(match[0], "href");
        if (!info.canonical_url.empty()) {
            info.canonical_url = UrlParser::resolve(info.base_url, info.canonical_url);
        }
    }
    
    // Extract all links
    std::regex link_regex(
        R"(<a\s[^>]*href\s*=\s*[\"']?([^\"'\s>]+)[\"']?[^>]*>)",
        std::regex::icase
    );
    
    std::string::const_iterator search_start(html.cbegin());
    std::smatch link_match;
    
    while (std::regex_search(search_start, html.cend(), link_match, link_regex)) {
        LinkInfo link_info;
        
        std::string href = link_match[1].str();
        href = decode_html_entities(href);
        link_info.href = href;
        
        // Check for rel="nofollow"
        std::string tag = link_match[0].str();
        link_info.rel = extract_attribute(tag, "rel");
        if (link_info.rel.find("nofollow") != std::string::npos) {
            link_info.nofollow = true;
        }
        
        info.links.push_back(link_info);
        search_start = link_match.suffix().first;
    }
    
    return info;
}

std::vector<std::string> HtmlParser::extract_links(
    const std::string& html, 
    const std::string& base_url
) {
    std::vector<std::string> links;
    std::set<std::string> seen;
    
    // Get base URL from HTML or use provided
    std::string effective_base = find_base_href(html);
    if (effective_base.empty()) {
        effective_base = base_url;
    }
    
    // Regex to match href attributes in anchor tags
    // Handles: href="url", href='url', href=url
    std::regex link_regex(
        R"(<a\s[^>]*?href\s*=\s*(?:\"([^\"]*)\"|'([^']*)'|([^\s>]+)))",
        std::regex::icase
    );
    
    std::string::const_iterator search_start(html.cbegin());
    std::smatch match;
    
    while (std::regex_search(search_start, html.cend(), match, link_regex)) {
        // Get the href value from whichever capture group matched
        std::string href;
        if (match[1].matched) {
            href = match[1].str();
        } else if (match[2].matched) {
            href = match[2].str();
        } else if (match[3].matched) {
            href = match[3].str();
        }
        
        if (!href.empty()) {
            // Decode HTML entities
            href = decode_html_entities(href);
            
            // Resolve relative URL
            std::string absolute_url = UrlParser::resolve(effective_base, href);
            
            // Normalize and deduplicate
            if (!absolute_url.empty()) {
                std::string normalized = UrlParser::normalize(absolute_url);
                if (!normalized.empty() && seen.find(normalized) == seen.end()) {
                    seen.insert(normalized);
                    links.push_back(normalized);
                }
            }
        }
        
        search_start = match.suffix().first;
    }
    
    return links;
}

std::string HtmlParser::extract_title(const std::string& html) {
    std::regex title_regex(
        R"(<title[^>]*>\s*([\s\S]*?)\s*</title>)",
        std::regex::icase
    );
    
    std::smatch match;
    if (std::regex_search(html, match, title_regex)) {
        std::string title = match[1].str();
        title = decode_html_entities(title);
        
        // Clean up whitespace
        title.erase(std::remove(title.begin(), title.end(), '\n'), title.end());
        title.erase(std::remove(title.begin(), title.end(), '\r'), title.end());
        
        // Trim
        size_t start = title.find_first_not_of(" \t");
        size_t end = title.find_last_not_of(" \t");
        if (start != std::string::npos && end != std::string::npos) {
            return title.substr(start, end - start + 1);
        }
    }
    
    return "";
}

bool HtmlParser::is_html_content(const std::string& content_type) {
    std::string lower = content_type;
    std::transform(lower.begin(), lower.end(), lower.begin(), ::tolower);
    
    return lower.find("text/html") != std::string::npos ||
           lower.find("application/xhtml") != std::string::npos;
}

std::vector<std::string> HtmlParser::filter_crawlable(
    const std::vector<std::string>& links,
    const std::string& /*base_url*/
) {
    std::vector<std::string> filtered;
    
    for (const auto& link : links) {
        if (!UrlParser::is_valid_http_url(link)) {
            continue;
        }
        
        // Skip common non-content extensions
        std::string lower = link;
        std::transform(lower.begin(), lower.end(), lower.begin(), ::tolower);
        
        static const std::vector<std::string> skip_extensions = {
            ".jpg", ".jpeg", ".png", ".gif", ".bmp", ".svg", ".webp",
            ".pdf", ".doc", ".docx", ".xls", ".xlsx", ".ppt", ".pptx",
            ".zip", ".tar", ".gz", ".rar", ".7z",
            ".mp3", ".mp4", ".avi", ".mov", ".wmv", ".flv",
            ".exe", ".dmg", ".iso",
            ".css", ".js", ".json", ".xml"
        };
        
        bool skip = false;
        for (const auto& ext : skip_extensions) {
            if (lower.size() >= ext.size() &&
                lower.compare(lower.size() - ext.size(), ext.size(), ext) == 0) {
                skip = true;
                break;
            }
        }
        
        if (!skip) {
            filtered.push_back(link);
        }
    }
    
    return filtered;
}

std::string HtmlParser::find_base_href(const std::string& html) {
    std::regex base_regex(
        R"(<base[^>]+href\s*=\s*[\"']?([^\"'\s>]+)[\"']?)",
        std::regex::icase
    );
    
    std::smatch match;
    if (std::regex_search(html, match, base_regex)) {
        return decode_html_entities(match[1].str());
    }
    
    return "";
}

std::string HtmlParser::extract_attribute(
    const std::string& tag, 
    const std::string& attr_name
) {
    std::regex attr_regex(
        attr_name + R"(\s*=\s*(?:\"([^\"]*)\"|'([^']*)'|([^\s>]+)))",
        std::regex::icase
    );
    
    std::smatch match;
    if (std::regex_search(tag, match, attr_regex)) {
        if (match[1].matched) return match[1].str();
        if (match[2].matched) return match[2].str();
        if (match[3].matched) return match[3].str();
    }
    
    return "";
}

std::string HtmlParser::decode_html_entities(const std::string& str) {
    std::string result = str;
    
    // Common HTML entities
    static const std::vector<std::pair<std::string, std::string>> entities = {
        {"&amp;", "&"},
        {"&lt;", "<"},
        {"&gt;", ">"},
        {"&quot;", "\""},
        {"&apos;", "'"},
        {"&#39;", "'"},
        {"&nbsp;", " "},
        {"&#x2F;", "/"},
        {"&#47;", "/"},
    };
    
    for (const auto& [entity, replacement] : entities) {
        size_t pos = 0;
        while ((pos = result.find(entity, pos)) != std::string::npos) {
            result.replace(pos, entity.length(), replacement);
            pos += replacement.length();
        }
    }
    
    // Handle numeric entities (&#NNN; and &#xHHH;)
    std::regex numeric_entity(R"(&#(\d+);)");
    std::smatch match;
    while (std::regex_search(result, match, numeric_entity)) {
        int code = std::stoi(match[1].str());
        if (code < 128) {
            result.replace(match.position(), match.length(), 1, static_cast<char>(code));
        }
    }
    
    return result;
}

std::pair<bool, bool> HtmlParser::check_meta_robots(const std::string& html) {
    bool noindex = false;
    bool nofollow = false;
    
    std::regex meta_regex(
        R"(<meta[^>]+name\s*=\s*[\"']?robots[\"']?[^>]*>)",
        std::regex::icase
    );
    
    std::smatch match;
    if (std::regex_search(html, match, meta_regex)) {
        std::string content = extract_attribute(match[0].str(), "content");
        std::transform(content.begin(), content.end(), content.begin(), ::tolower);
        
        noindex = content.find("noindex") != std::string::npos;
        nofollow = content.find("nofollow") != std::string::npos;
    }
    
    return {noindex, nofollow};
}

} // namespace crawler
