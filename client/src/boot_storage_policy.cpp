#include <repxe/core.hpp>
#include <algorithm>
#include <regex>
#include <set>
#include <stdexcept>

namespace repxe {
namespace {
std::string lower(std::string value){std::transform(value.begin(),value.end(),value.begin(),[](unsigned char c){return c>='A'&&c<='Z'?c+32:c;});return value;}
}
Json dell_boot_storage_plan(const std::string& manufacturer,const Json& controllers){
    const auto vendor=lower(manufacturer);
    if(vendor!="dell"&&vendor!="dell inc."&&vendor!="dell inc"&&vendor!="dell computer corporation")return Json::array();
    if(!controllers.is_array()||controllers.size()>256)throw std::runtime_error("Storage controller inventory exceeds its bound");
    const std::set<std::string> services{"iastorac","iastorvd","iastorvd21","iastoravc","iastorv"};
    std::set<std::string> seen;Json result=Json::array();
    for(const auto& controller:controllers){
        if(lower(controller.value("class",""))!="scsiadapter"||!controller.value("started",false)||!services.contains(lower(controller.value("service",""))))continue;
        auto id=controller.value("instanceId","");
        if(!lower(id).starts_with("pci\\ven_8086&dev_"))throw std::runtime_error("Dell RST controller identity is not an Intel PCI device");
        auto inf=lower(controller.value("inf",""));
        if(!std::regex_match(inf,std::regex(R"([a-z0-9_-]+\.inf)")))throw std::runtime_error("Dell RST controller INF is missing or unsafe");
        // Inbox drivers are already provided by Windows. Carry only OEM packages.
        if(!inf.starts_with("oem"))continue;
        if(!std::regex_match(inf,std::regex(R"(oem[0-9]{1,6}\.inf)")))throw std::runtime_error("Dell RST published INF name is invalid");
        if(controller.value("startType",-1)!=0)throw std::runtime_error("Dell RST controller does not have a boot-start driver");
        if(controller.value("driverVersion","").empty()||controller.value("provider","").empty())throw std::runtime_error("Dell RST controller driver identity is incomplete");
        if(!seen.insert(inf).second)continue;
        if(result.size()>=16)throw std::runtime_error("Too many active Dell RST driver packages");
        auto item=controller;item["inf"]=inf;item["required"]=true;item["source"]="winpe-active-dell-storage";result.push_back(item);
    }
    return result;
}
}
