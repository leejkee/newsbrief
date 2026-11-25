#include <newsbrief_api/newsbrief_api.hpp>
#include <newsbrief_store/newsbrief_store.hpp>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <thread>

using namespace brief;
namespace {
void require(bool ok,const char* msg) { if(!ok) throw std::runtime_error(msg); }
template<class F> void fails(F f) {
    try { f(); } catch(const std::exception&) { return; }
    throw std::runtime_error("expected failure");
}
struct Temp {
    Path path;
    Temp() {
        char pattern[]="/tmp/newsbrief-XXXXXX";
        if(!mkdtemp(pattern)) throw std::runtime_error("mkdtemp");
        path=pattern;
    }
    ~Temp() { std::filesystem::remove_all(path); }
};
}
int main() {
    try {
        Temp dir;
        Path path = dir.path/"db";
        Path sample = Path(__FILE__).parent_path().parent_path()/"examples/daily.toml";
        Store db(path);
        auto a=db.add(sample), b=db.add(sample);
        require(a!=b && a.size()==64,"identity");
        constexpr Number ts=1730476800; // 2024-11-02 00:00 in Shanghai
        require(db.publish(a,"first",ts,"A")==1 && db.publish(b,"first",ts,"B")==1,"independent counters");
        fails([&]{db.publish(a,"first",ts,"duplicate");});
        auto configdir=dir.path/"configs";
        std::filesystem::create_directory(configdir);
        std::ifstream input(sample);
        std::string config((std::istreambuf_iterator<char>(input)),{});
        config.replace(config.find("嵌入式日报"),std::string("嵌入式日报").size(),"改名");
        auto file=configdir/"renamed.toml";
        std::ofstream(file) << "topic_id = \"" << a << "\"\n" << config;
        db.reload(configdir);
        std::filesystem::copy_file(file,configdir/"duplicate.toml");
        fails([&]{db.reload(configdir);});
        Store reader(path,true);
        require(reader.exists(a) && reader.topics().dump().find("改名")!=std::string::npos,"reload");
        httplib::Server server;
        routes(server,path);
        int port=server.bind_to_any_port("127.0.0.1");
        require(port>0,"bind");
        std::thread thread([&]{server.listen_after_bind();});
        try {
            httplib::Client client("127.0.0.1",port);
            auto get=[&](std::string route,int status) {
                auto r=client.Get(route.c_str());
                require(r && r->status==status,"HTTP status"); return Json::parse(r->body);
            };
            std::string base="/v1/topics/"+a+"/issues";
            require(get("/v1/topics",200).size()==2,"topics");
            require(get(base+"/latest",200)["generated_on"]=="2024-11-02","local date");
            require(get(base+"/1",200)["body_md"]=="A","read body");
            require(get("/v1/topics/missing/issues",404)["error"]=="topic_not_found","unknown topic");
            db.cleanup(ts+15*86400-1);
            require(get(base,200).size()==1,"notice day");
            db.cleanup(ts+15*86400);
            require(get(base,200).empty(),"removed");
            require(get(base+"/latest",404)["error"]=="no_issue","empty latest");
            require(get(base+"/1",404)["error"]=="issue_not_found","expired issue");
            require(db.publish(a,"second",ts+16*86400,"C")==2,"counter after rollback and cleanup");
        } catch(...) { server.stop(); thread.join(); throw; }
        server.stop(); thread.join();
    } catch(const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
