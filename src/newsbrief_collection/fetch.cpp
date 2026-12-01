#include <newsbrief_collection/newsbrief_collection.hpp>
#include "collection.hpp"
#include <curl/curl.h>
#include <memory>
#include <stdexcept>

namespace brief::collection {
namespace {
size_t receive(char* bytes,size_t size,size_t count,void* target) {
    auto& text=*static_cast<std::string*>(target);
    size_t n=size*count;
    if(n>4*1024*1024-text.size()) return 0;
    try {text.append(bytes,n);} catch(...) {return 0;}
    return n;
}
}
std::string fetch_feed(const std::string& url) {
    std::unique_ptr<CURL,decltype(&curl_easy_cleanup)> curl(curl_easy_init(),curl_easy_cleanup);
    if(!curl) throw std::runtime_error("feed HTTP setup failed");
    std::string text;
    auto set=[&](CURLoption opt,auto value) {
        if(curl_easy_setopt(curl.get(),opt,value)!=CURLE_OK) throw std::runtime_error("feed HTTP setup failed");
    };
    set(CURLOPT_URL,url.c_str()); set(CURLOPT_PROTOCOLS_STR,"http,https");
    set(CURLOPT_CONNECTTIMEOUT,8L); set(CURLOPT_TIMEOUT,25L); set(CURLOPT_NOSIGNAL,1L);
    set(CURLOPT_USERAGENT,"newsbrief/1"); set(CURLOPT_WRITEFUNCTION,&receive); set(CURLOPT_WRITEDATA,&text);
    if(curl_easy_perform(curl.get())!=CURLE_OK) throw std::runtime_error("feed download failed");
    long status=0;
    curl_easy_getinfo(curl.get(),CURLINFO_RESPONSE_CODE,&status);
    if(status!=200) throw std::runtime_error("feed HTTP "+std::to_string(status));
    return text;
}
}

namespace brief {
std::size_t check_feed(const std::string& url) {
    if (!url.starts_with("http://") && !url.starts_with("https://"))
        throw std::runtime_error("feed URL must start with http:// or https://");
    return collection::parse_feed(collection::fetch_feed(url)).size();
}
}
