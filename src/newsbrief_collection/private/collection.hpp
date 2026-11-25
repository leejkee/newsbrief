#pragma once
#include <ctime>
#include <optional>
#include <string>
#include <vector>

namespace brief::collection {
std::string fetch_feed(const std::string& url);
struct Article {
    std::string id, link, title, summary;
    std::optional<std::time_t> published;
};
std::vector<Article> parse_feed(const std::string& xml);
std::vector<std::string> draft(const std::vector<Article>& articles);
std::string edit(const std::vector<Article>& articles, const std::vector<std::string>& lines,
                 const std::string& diff);
}
