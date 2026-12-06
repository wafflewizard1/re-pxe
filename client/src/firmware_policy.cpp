#include <repxe/core.hpp>
#include <algorithm>
#include <map>
#include <regex>
#include <sstream>
#include <set>
#include <stdexcept>

namespace repxe {
namespace {
std::string folded(std::string text){
    std::transform(text.begin(),text.end(),text.begin(),[](unsigned char c){return c>='A'&&c<='Z'?c+('a'-'A'):c;});return text;
}
std::string stripped(std::string text){
    auto first=text.find_first_not_of(" \t\r\n");if(first==std::string::npos)return {};
    text=text.substr(first,text.find_last_not_of(" \t\r\n")-first+1);
    if(text.size()>=2&&text.front()=='"'&&text.back()=='"')text=text.substr(1,text.size()-2);
    return text;
}
std::string inf_text(std::string_view bytes){
    if(bytes.size()>16*MiB)throw std::runtime_error("INF exceeds the firmware inspection size limit");
    std::string text;
    if(bytes.size()>=2&&((static_cast<unsigned char>(bytes[0])==255&&static_cast<unsigned char>(bytes[1])==254)||(static_cast<unsigned char>(bytes[0])==254&&static_cast<unsigned char>(bytes[1])==255))){
        if(bytes.size()%2)throw std::runtime_error("Truncated UTF-16 INF");
        const bool little=static_cast<unsigned char>(bytes[0])==255;
        for(size_t i=2;i<bytes.size();i+=2){
            auto a=static_cast<unsigned char>(bytes[i]),b=static_cast<unsigned char>(bytes[i+1]);
            unsigned value=little?a+(b<<8):b+(a<<8);
            if(!value)throw std::runtime_error("Embedded NUL in INF");
            if(value>=0xd800&&value<=0xdbff){
                if(i+3>=bytes.size())throw std::runtime_error("Truncated UTF-16 INF surrogate");
                i+=2;a=static_cast<unsigned char>(bytes[i]);b=static_cast<unsigned char>(bytes[i+1]);
                unsigned low=little?a+(b<<8):b+(a<<8);
                if(low<0xdc00||low>0xdfff)throw std::runtime_error("Invalid UTF-16 INF surrogate");
                value=0x10000+((value-0xd800)<<10)+(low-0xdc00);
            }else if(value>=0xdc00&&value<=0xdfff)throw std::runtime_error("Invalid UTF-16 INF surrogate");
            if(value<128)text+=static_cast<char>(value);
            else if(value<0x800){text+=static_cast<char>(0xc0|(value>>6));text+=static_cast<char>(0x80|(value&63));}
            else if(value<0x10000){text+=static_cast<char>(0xe0|(value>>12));text+=static_cast<char>(0x80|((value>>6)&63));text+=static_cast<char>(0x80|(value&63));}
            else{text+=static_cast<char>(0xf0|(value>>18));text+=static_cast<char>(0x80|((value>>12)&63));text+=static_cast<char>(0x80|((value>>6)&63));text+=static_cast<char>(0x80|(value&63));}
        }
    }else{
        text=std::string(bytes);
        if(text.starts_with("\xef\xbb\xbf"))text.erase(0,3);
        if(text.find('\0')!=std::string::npos)throw std::runtime_error("Unsupported INF encoding or embedded NUL");
    }
    return text;
}
std::string uncomment(std::string line){
    bool quoted=false;
    for(size_t i=0;i<line.size();++i){
        if(line[i]=='"')quoted=!quoted;
        else if(line[i]==';'&&!quoted){line.resize(i);break;}
    }
    return stripped(line);
}
std::string relative_inf_path(std::string name){
    std::replace(name.begin(),name.end(),'\\','/');
    auto invalid=[&](){throw std::runtime_error("Unsafe or unsupported CopyINF dependency: "+name);};
    if(name.empty()||name.front()=='/'||name.size()>4096)invalid();
    std::istringstream path(name);std::string part,result;
    while(std::getline(path,part,'/')){
        if(part==".")continue;
        if(part.empty()||part==".."||part.back()=='.'||part.back()==' '||part.find_first_of(":*?\"<>|")!=std::string::npos||
           std::any_of(part.begin(),part.end(),[](unsigned char c){return c<32;}))invalid();
        const auto stem=folded(part.substr(0,part.find('.')));
        if(stem=="con"||stem=="prn"||stem=="aux"||stem=="nul"||
           (stem.size()==4&&(stem.starts_with("com")||stem.starts_with("lpt"))&&stem.back()>='0'&&stem.back()<='9'))invalid();
        if(!result.empty())result+='/';
        result+=part;
    }
    if(name.back()=='/'||!folded(result).ends_with(".inf"))invalid();
    return result;
}
std::vector<std::string> copy_inf_paths(std::string_view bytes){
    std::istringstream input(inf_text(bytes));std::string line,logical,section;
    std::map<std::string,std::vector<std::string>> strings;std::vector<std::string> pending,result;
    while(std::getline(input,line)){
        line=uncomment(line);
        if(!line.empty()&&line.back()=='\\'){logical+=line.substr(0,line.size()-1);continue;}
        line=folded(logical+line);logical.clear();if(line.empty())continue;
        if(line.front()=='['&&line.back()==']'){section=stripped(line.substr(1,line.size()-2));continue;}
        const auto eq=line.find('=');if(eq==std::string::npos)continue;
        auto key=stripped(line.substr(0,eq)),value=line.substr(eq+1);
        if(section=="strings"||section.starts_with("strings.")){strings[key].push_back(stripped(value));continue;}
        if(key!="copyinf")continue;
        bool quoted=false;std::string field;
        for(char c:value){if(c=='"')quoted=!quoted;if(c==','&&!quoted){pending.push_back(stripped(field));field.clear();}else field+=c;}
        pending.push_back(stripped(field));
    }
    size_t expansions=0;
    while(!pending.empty()){
        if(++expansions>256)throw std::runtime_error("CopyINF dependency inspection exceeds its bound");
        auto name=pending.back();pending.pop_back();auto begin=name.find('%');
        if(begin!=std::string::npos){
            auto end=name.find('%',begin+1);if(end==std::string::npos)throw std::runtime_error("Invalid CopyINF string token");
            auto token=strings.find(name.substr(begin+1,end-begin-1));
            if(token==strings.end())throw std::runtime_error("Cannot resolve CopyINF dependency");
            for(const auto& value:token->second)pending.push_back(name.substr(0,begin)+value+name.substr(end+1));
            continue;
        }
        // Windows permits subdirectories relative to the referring INF.
        result.push_back(relative_inf_path(name));
    }
    return result;
}
}

bool skip_firmware_updates(const Json& policy){
    if(policy.contains("skipFirmwareUpdates")&&!policy.at("skipFirmwareUpdates").is_boolean())throw std::runtime_error("skipFirmwareUpdates must be a boolean");
    return policy.value("skipFirmwareUpdates",true);
}

std::string firmware_update_reason(std::string_view bytes){
    const auto text=inf_text(bytes);
    std::map<std::string,std::vector<std::string>> strings,version;
    std::istringstream stream(text);std::string line,section,logical;
    bool resource=false,firmware_id=false,firmware_file=false;
    const std::regex uefi(R"((^|[,\s"])uefi\\res_\{[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}\})");
    while(std::getline(stream,line)){
        line=uncomment(line);
        if(!line.empty()&&line.back()=='\\'){logical+=line.substr(0,line.size()-1);continue;}
        line=folded(logical+line);logical.clear();if(line.empty())continue;
        if(line.front()=='['&&line.back()==']'){section=stripped(line.substr(1,line.size()-2));continue;}
        auto eq=line.find('=');
        const bool is_strings=section=="strings"||section.starts_with("strings.");
        if(eq!=std::string::npos){
            auto key=folded(stripped(line.substr(0,eq))),value=folded(stripped(line.substr(eq+1)));
            if(section=="version")version[key].push_back(value);
            if(is_strings)strings[key].push_back(value);
            // Firmware resources can also be targeted by extension packages.
            if(!is_strings&&std::regex_search(line.substr(eq+1),uefi))resource=true;
        }
        if(!is_strings){
            std::vector<std::string> fields;std::string field;bool quoted=false;
            for(char c:line){if(c=='"')quoted=!quoted;if(c==','&&!quoted){fields.push_back(stripped(field));field.clear();}else field+=c;}
            fields.push_back(stripped(field));
            if(fields.size()>=3&&(fields[0]=="hkr"||fields[0]=="hklm")){
                firmware_id=firmware_id||fields[2]=="firmwareid";
                firmware_file=firmware_file||fields[2]=="firmwarefilename";
            }
        }
    }
    if(!logical.empty())throw std::runtime_error("Unterminated INF continuation");
    auto matches=[&](const std::string& key,const std::string& expected){
        std::vector<std::string> pending=version[key];
        for(size_t count=0;!pending.empty()&&count<256;++count){
            auto value=pending.back();pending.pop_back();if(value==expected)return true;
            if(value.size()>2&&value.front()=='%'&&value.back()=='%'){
                auto found=strings.find(value.substr(1,value.size()-2));
                if(found!=strings.end())pending.insert(pending.end(),found->second.begin(),found->second.end());
            }
        }
        return false;
    };
    if(matches("class","firmware"))return "firmware-class";
    if(matches("classguid","{f2e7dd72-6468-4e36-b6f1-6488f42c1b52}"))return "firmware-class-guid";
    if(resource)return "uefi-firmware-resource";
    if(firmware_id&&firmware_file)return "firmware-update-directives";
    return {};
}

Json firmware_skip_result(const std::string& inf,const std::string& reason){
    if(reason.empty())throw std::runtime_error("A firmware skip requires detection evidence");
    return {{"inf",inf},{"status","skipped-firmware-policy"},{"reason",reason},{"policy","skipFirmwareUpdates"},{"changed",false},{"rebootRequired",false}};
}

Json inspect_firmware_package(const std::string& inf,const std::function<std::string(const std::string&)>& read){
    std::vector<std::string> pending{relative_inf_path(inf)};std::set<std::string> seen;
    while(!pending.empty()){
        auto name=pending.back();pending.pop_back();if(!seen.insert(folded(name)).second)continue;
        if(seen.size()>256)throw std::runtime_error("CopyINF package inspection exceeds its bound");
        auto text=read(name),reason=firmware_update_reason(text);
        if(!reason.empty())return {{"reason",name==inf?reason:"firmware-copyinf-dependency"},{"firmwareInf",name},{"detection",reason}};
        const auto slash=name.rfind('/');const auto parent=slash==std::string::npos?std::string():name.substr(0,slash+1);
        for(const auto& dependency:copy_inf_paths(text)){
            auto child=parent+dependency;
            if(child.size()>4096)throw std::runtime_error("CopyINF dependency path exceeds its bound");
            pending.push_back(std::move(child));
        }
    }
    return {{"reason",""}};
}
Json firmware_policy_result(const Json& policy,const std::string& inf,const std::function<std::string(const std::string&)>& read){
    if(!skip_firmware_updates(policy))return Json();
    Json inspected;
    try{inspected=inspect_firmware_package(inf,read);}
    catch(const std::exception& e){
        auto result=firmware_skip_result(inf,"firmware-inspection-unavailable");
        result["inspectionError"]=std::string(e.what()).substr(0,2048);
        return result;
    }
    auto reason=inspected.at("reason").get<std::string>();if(reason.empty())return Json();
    auto result=firmware_skip_result(inf,reason);
    if(inspected.at("firmwareInf").get<std::string>()!=inf)result["firmwareDependency"]=inspected.at("firmwareInf");
    return result;
}
}
