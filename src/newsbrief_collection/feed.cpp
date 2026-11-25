#include "collection.hpp"
#include <pugixml.hpp>
#include <curl/curl.h>
#include <chrono>
#include <regex>
#include <stdexcept>
#include <string_view>

namespace brief::collection {
namespace {
std::string_view local(pugi::xml_node node) {
    std::string_view name = node.name();
    return name.substr(name.find(':') + 1);
}
pugi::xml_node child(pugi::xml_node node, std::string_view name) {
    for (auto n : node.children()) if (local(n) == name) return n;
    return {};
}
void append_text(pugi::xml_node root, std::string& text) {
    auto node=root.first_child();
    while(node) {
        if(node.type()==pugi::node_pcdata || node.type()==pugi::node_cdata) text+=node.value();
        else text+=' ';
        if(node.first_child()) {
            node=node.first_child();
            continue;
        }
        while(node!=root && !node.next_sibling()) {
            node=node.parent();
            if(node!=root) text+=' ';
        }
        if(node==root) break;
        node=node.next_sibling();
    }
}
std::string field(pugi::xml_node n, std::string_view name) {
    std::string result;
    append_text(child(n,name),result);
    auto first=result.find_first_not_of(" \r\t\n");
    if(first==std::string::npos) return {};
    return result.substr(first,result.find_last_not_of(" \r\t\n")-first+1);
}
std::optional<std::time_t> date(const std::string& s) {
    if (s.empty()) return {};
    // Atom uses RFC 3339. curl_getdate handles the mail-style dates used by RSS.
    static const std::regex iso(R"((\d{4})-(\d{2})-(\d{2})[Tt](\d{2}):(\d{2}):(\d{2})(?:\.\d+)?(?:[Zz]|([+-])(\d{2}):(\d{2})))");
    std::smatch m;
    if (std::regex_match(s,m,iso)) {
        using namespace std::chrono;
        auto num=[&](int i){return std::stoi(m[i]);};
        year_month_day day=year{num(1)}/num(2)/num(3);
        if (!day.ok() || num(4)>23 || num(5)>59 || num(6)>60) throw std::runtime_error("invalid date");
        int offset=0;
        if(m[7].matched) {
            if(num(8)>23 || num(9)>59) throw std::runtime_error("invalid offset");
            offset=(num(8)*60+num(9))*(m[7]=="-" ? -1 : 1);
        }
        auto utc=sys_days(day)+hours(num(4))+minutes(num(5)-offset)+seconds(num(6));
        return system_clock::to_time_t(utc);
    }
    auto value=curl_getdate(s.c_str(),nullptr);
    if(value==-1) throw std::runtime_error("invalid date");
    return value;
}
}
std::vector<Article> parse_feed(const std::string& xml) {
    pugi::xml_document doc;
    if (!doc.load_buffer(xml.data(),xml.size())) throw std::runtime_error("invalid XML");
    auto root=doc.document_element();
    bool atom=local(root)=="feed";
    auto entries=atom ? root : child(root,"channel");
    if (!atom && (local(root)!="rss" || !entries)) throw std::runtime_error("unsupported feed");
    std::vector<Article> articles;
    for(auto n : entries.children()) {
        if(local(n)!=(atom ? "entry" : "item")) continue;
        Article a;
        a.title=field(n,"title");
        a.id=field(n,atom ? "id" : "guid");
        a.summary=field(n,atom ? "summary" : "description");
        if(a.summary.empty()) a.summary=field(n,atom ? "content" : "encoded");
        if(atom) {
            for(auto link:n.children()) {
                std::string_view rel=link.attribute("rel").value();
                if(local(link)=="link" && (rel.empty() || rel=="alternate")) {
                    a.link=link.attribute("href").value(); break;
                }
            }
        } else a.link=field(n,"link");
        if(a.title.empty() || !(a.link.starts_with("http://") || a.link.starts_with("https://")) ||
           a.link.find_first_of(" \t\r\n<>\\")!=std::string::npos) continue;
        if(a.id.empty()) a.id=a.link;
        auto stamp=field(n,atom ? "published" : "pubDate");
        if(stamp.empty()) stamp=field(n,atom ? "updated" : "date");
        a.published=date(stamp);
        articles.push_back(std::move(a));
    }
    return articles;
}
}
