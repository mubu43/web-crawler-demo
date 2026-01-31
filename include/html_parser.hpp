#ifndef HTML_PARSER_HPP
#define HTML_PARSER_HPP

/**
 * @file html_parser.hpp
 * @brief HTML parsing for link extraction
 * 
 * Provides functionality to parse HTML content and extract links
 * from anchor tags, as well as other metadata like page titles.
 * 
 * DESIGN DECISIONS:
 * - Simple regex-based parsing (sufficient for link extraction)
 * - Handles malformed HTML gracefully
 * - Extracts only href links from <a> tags
 * - Title extraction for better crawl results
 */

#include <string>
#include <vector>
#include <set>

namespace crawler {

/**
 * @struct LinkInfo
 * @brief Information about an extracted link
 */
struct LinkInfo {
    std::string href;      ///< The href attribute value
    std::string text;      ///< Link text (anchor text)
    std::string rel;       ///< rel attribute if present
    bool nofollow = false; ///< Whether rel="nofollow" is set
};

/**
 * @struct PageInfo
 * @brief Extracted information from an HTML page
 */
struct PageInfo {
    std::string title;              ///< Page title from <title> tag
    std::vector<LinkInfo> links;    ///< All extracted links
    std::string base_url;           ///< <base> tag href if present
    std::string canonical_url;      ///< rel="canonical" link if present
    bool noindex = false;           ///< Meta robots noindex
    bool nofollow = false;          ///< Meta robots nofollow
};

/**
 * @class HtmlParser
 * @brief Parses HTML content to extract links and metadata
 * 
 * This parser uses regular expressions to extract information from
 * HTML content. While not as robust as a full DOM parser, it is
 * sufficient for link extraction and handles most real-world HTML.
 * 
 * Thread Safety: All methods are thread-safe (stateless).
 */
class HtmlParser {
public:
    /**
     * @brief Parse HTML and extract all information
     * @param html The HTML content to parse
     * @param base_url The base URL for resolving relative links
     * @return PageInfo structure with extracted data
     */
    static PageInfo parse(const std::string& html, const std::string& base_url);
    
    /**
     * @brief Extract all links from HTML content
     * @param html The HTML content to parse
     * @param base_url The base URL for resolving relative links
     * @return Vector of absolute URLs
     * 
     * This is a convenience method that just extracts href values
     * and resolves them to absolute URLs.
     */
    static std::vector<std::string> extract_links(
        const std::string& html, 
        const std::string& base_url
    );
    
    /**
     * @brief Extract the page title
     * @param html The HTML content
     * @return Page title, or empty string if not found
     */
    static std::string extract_title(const std::string& html);
    
    /**
     * @brief Check if URL should be followed based on content type
     * @param content_type The Content-Type header value
     * @return true if the content should be parsed for links
     */
    static bool is_html_content(const std::string& content_type);
    
    /**
     * @brief Filter links to only include valid crawlable URLs
     * @param links Raw extracted links
     * @param base_url Base URL for context
     * @return Filtered list of valid URLs
     */
    static std::vector<std::string> filter_crawlable(
        const std::vector<std::string>& links,
        const std::string& base_url
    );

private:
    /**
     * @brief Find <base> tag href if present
     */
    static std::string find_base_href(const std::string& html);
    
    /**
     * @brief Extract attribute value from a tag
     */
    static std::string extract_attribute(
        const std::string& tag, 
        const std::string& attr_name
    );
    
    /**
     * @brief Decode HTML entities in a string
     */
    static std::string decode_html_entities(const std::string& str);
    
    /**
     * @brief Check meta robots tag
     */
    static std::pair<bool, bool> check_meta_robots(const std::string& html);
};

} // namespace crawler

#endif // HTML_PARSER_HPP
