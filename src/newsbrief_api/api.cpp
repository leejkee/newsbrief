#include <newsbrief_api/newsbrief_api.hpp>
#include <newsbrief_store/newsbrief_store.hpp>
#include <charconv>

namespace brief {
namespace {
void reply(httplib::Response& res, const Json& data, int status = 200) {
    res.status = status;
    res.set_content(data.dump(), "application/json; charset=utf-8");
}
}
void routes(httplib::Server& server, const Path& path) {
    server.Get("/v1/topics",[path](const auto&, auto& res) {
        reply(res,Store(path,true).topics());
    });
    auto handler = [path](const httplib::Request& req, httplib::Response& res) {
        Store db(path,true);
        std::string id = req.matches[1];
        if(!db.exists(id)) return reply(res,{{"error","topic_not_found"}},404);
        if(req.matches.size() == 2) return reply(res,db.issues(id));
        std::string key = req.matches[2];
        Number n = 0;
        if(key != "latest") {
            auto [end,ec] = std::from_chars(key.data(),key.data()+key.size(),n);
            if(ec != std::errc{} || end != key.data()+key.size() || n <= 0)
                return reply(res,{{"error","issue_not_found"}},404);
        }
        auto issue = db.issue(id,n);
        if(issue.is_null()) return reply(res,{{"error",n ? "issue_not_found" : "no_issue"}},404);
        reply(res,issue);
    };
    server.Get(R"(/v1/topics/([^/]+)/issues)",handler);
    server.Get(R"(/v1/topics/([^/]+)/issues/(latest))",handler);
    server.Get(R"(/v1/topics/([^/]+)/issues/([^/]+))",handler);
    server.set_exception_handler([](const auto&,auto& res,std::exception_ptr) {
        reply(res,{{"error","internal_error"}},500);
    });
}
}
