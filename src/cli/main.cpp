#include <newsbrief_collection/newsbrief_collection.hpp>
#include <newsbrief_api/newsbrief_api.hpp>
#include <newsbrief_store/newsbrief_store.hpp>
#include "topic_config.hpp"
#include <cstdlib>
#include <ctime>
#include <iostream>
#include <vector>

int main(int argc, char** argv) {
    using namespace brief;
    try {
        const auto mode=run_mode();
        const char* env = std::getenv("NEWSBRIEF_DB");
        Path path = env ? env : (mode==RunMode::release ? "/var/lib/newsbrief/newsbrief.sqlite3" : "newsbrief.sqlite3");
        const char* provider_env = std::getenv("NEWSBRIEF_PROVIDER");
        const std::string provider = provider_env && *provider_env ? provider_env : "deepseek";
        std::vector<std::string> args(argv+1,argv+argc);
        if(args == std::vector<std::string>{"topic","init"}) {
            std::cout << prepare_topic_config(mode).string() << '\n';
        } else if(args.size()==3 && args[0]=="topic" && args[1]=="add") {
            std::cout << Store(path).add(args[2]) << '\n';
        } else if(args.size()==3 && args[0]=="feed" && args[1]=="list") {
            std::cout << Json(Store(path,true).feeds(args[2])).dump(2) << '\n';
        } else if(args.size()==3 && args[0]=="feed" && args[1]=="check") {
            const auto count=check_feed(args[2]);
            std::cout << "usable entries " << count << '\n';
        } else if(args.size()==4 && args[0]=="feed" && (args[1]=="add" || args[1]=="remove")) {
            const auto action=args[1]=="add" ? FeedAction::add : FeedAction::remove;
            const auto changed=Store(path).change_feed(args[2],args[3],action);
            std::cout << (changed ? "updated" : "unchanged") << '\n';
        } else if((args.size()>=4 && args[0]=="collect-offline") || (args.size()>=3 && args[0]=="collect")) {
            std::vector<Path> feeds(args.begin()+3,args.end());
            auto issue=args[0]=="collect" ? collect_model(path,args[1],args[2],feeds) : collect_offline(path,args[1],args[2],feeds);
            if(issue) std::cout << "published " << issue << '\n';
            else std::cout << "empty\n";
        } else if(args == std::vector<std::string>{"tick"}) {
            prepare_topic_config(mode);
            const auto result=tick(path,provider,std::time(nullptr));
            std::cout << "published " << result.published << ", empty " << result.empty
                      << ", skipped " << result.skipped << ", failed " << result.failures.size() << '\n';
            for (const auto& failure : result.failures)
                std::cerr << failure.topic_id << ": " << failure.reason << '\n';
            return result.failures.empty() ? 0 : 1;
        } else if(args.size()==4 && args[0]=="topic" && args[1]=="resume" && args[3]=="--no-collect") {
            change_topic(path,args[2],TopicAction::resume_deferred,provider,std::time(nullptr));
        } else if(args.size()==3 && args[0]=="topic" &&
                  (args[1]=="enable" || args[1]=="disable" || args[1]=="resume")) {
            auto action=TopicAction::resume;
            if (args[1]=="enable") action=TopicAction::enable;
            if (args[1]=="disable") action=TopicAction::disable;
            auto issue=change_topic(path,args[2],action,provider,std::time(nullptr));
            if (issue && *issue) std::cout << "published " << *issue << '\n';
            else if (issue) std::cout << "empty\n";
        } else if(args.size()==3 && args[0]=="topic" && args[1]=="export") {
            std::cout << Store(path,true).config(args[2]) << '\n';
        } else if(args.size()==3 && args[0]=="topic" && args[1]=="reload") {
            Store(path).reload(args[2]);
        } else if(args == std::vector<std::string>{"topic","status"}) {
            std::cout << Store(path).topics(true).dump(2) << '\n';
        } else if(args == std::vector<std::string>{"cleanup"}) {
            if (mode==RunMode::release) prepare_topic_config(mode);
            Store(path).cleanup(std::time(nullptr));
        } else if(!args.empty() && args[0]=="serve" && args.size()<=2) {
            int port = 8080;
            if(args.size()==2) {
                size_t consumed;
                port = std::stoi(args[1],&consumed);
                if(consumed != args[1].size() || port<1 || port>65535) throw std::runtime_error("invalid port");
            }
            const auto config=prepare_topic_config(mode);
            if (!std::filesystem::exists(path))
                throw std::runtime_error("database missing: "+path.string()+"; edit "+config.string()+
                                         " and run newsbrief topic add "+config.string());
            Store(path,true).topics();
            httplib::Server server;
            routes(server,path);
            if(!server.listen("127.0.0.1",port)) throw std::runtime_error("listen failed");
        } else {
            std::cerr << "newsbrief topic init | topic add FILE | topic export ID | topic reload DIR | topic status | topic enable ID | topic disable ID | topic resume ID [--no-collect] | feed list ID | feed check URL | feed add ID URL | feed remove ID URL | tick | collect-offline ID DIFF FEED... | collect ID deepseek|qwen [FEED...] | serve [PORT] | cleanup\n";
            return 2;
        }
    } catch(const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
