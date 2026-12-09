#include <repxe/boot_storage.hpp>
#include <windows.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <array>
#include <stdexcept>

namespace repxe {
namespace {
std::string text(const wchar_t* value){
    auto n=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,value,-1,nullptr,0,nullptr,nullptr);
    if(n<=0)throw std::runtime_error("Invalid storage controller text");
    std::string result(static_cast<size_t>(n),'\0');WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,value,-1,result.data(),n,nullptr,nullptr);result.pop_back();return result;
}
std::string reg_text(HKEY key,const wchar_t* name){
    std::array<wchar_t,4096> value{};DWORD size=sizeof(value);
    return RegGetValueW(key,nullptr,name,RRF_RT_REG_SZ,nullptr,value.data(),&size)==ERROR_SUCCESS?text(value.data()):std::string();
}
}
Json boot_storage_controllers(){
    auto devices=SetupDiGetClassDevsW(nullptr,nullptr,nullptr,DIGCF_ALLCLASSES|DIGCF_PRESENT);
    if(devices==INVALID_HANDLE_VALUE)throw std::runtime_error("Enumerate storage controllers");
    struct Guard {HDEVINFO h;~Guard(){SetupDiDestroyDeviceInfoList(h);}} guard{devices};
    Json result=Json::array();
    for(DWORD i=0;i<4096;++i){
        SP_DEVINFO_DATA device{};device.cbSize=sizeof(device);
        if(!SetupDiEnumDeviceInfo(devices,i,&device)){
            if(GetLastError()==ERROR_NO_MORE_ITEMS)return result;
            throw std::runtime_error("Read storage controller inventory");
        }
        auto property=[&](DWORD key){std::array<wchar_t,4096> value{};DWORD size=0,type=0;
            return SetupDiGetDeviceRegistryPropertyW(devices,&device,key,&type,reinterpret_cast<PBYTE>(value.data()),sizeof(value),&size)&&type==REG_SZ?std::wstring(value.data()):std::wstring();};
        auto cls=property(SPDRP_CLASS);if(_wcsicmp(cls.c_str(),L"SCSIAdapter"))continue;
        if(result.size()>=256)throw std::runtime_error("Storage controller inventory exceeds its bound");
        std::array<wchar_t,4096> id{};DWORD needed=0;
        if(!SetupDiGetDeviceInstanceIdW(devices,&device,id.data(),static_cast<DWORD>(id.size()),&needed))throw std::runtime_error("Read storage controller identity");
        ULONG status=0,problem=0;auto cr=CM_Get_DevNode_Status(&status,&problem,device.DevInst,0);
        auto service=property(SPDRP_SERVICE);
        Json item={{"class",text(cls.c_str())},{"instanceId",text(id.data())},{"service",text(service.c_str())},
                   {"started",cr==CR_SUCCESS&&(status&DN_STARTED)!=0},{"startType",-1},{"inf",""},{"provider",""},{"driverVersion",""}};
        auto key=SetupDiOpenDevRegKey(devices,&device,DICS_FLAG_GLOBAL,0,DIREG_DRV,KEY_READ);
        if(key!=INVALID_HANDLE_VALUE){item["inf"]=reg_text(key,L"InfPath");item["provider"]=reg_text(key,L"ProviderName");item["driverVersion"]=reg_text(key,L"DriverVersion");RegCloseKey(key);}
        if(!service.empty()){
            auto path=L"SYSTEM\\CurrentControlSet\\Services\\"+service;DWORD start=0,size=sizeof(start);
            if(RegGetValueW(HKEY_LOCAL_MACHINE,path.c_str(),L"Start",RRF_RT_REG_DWORD,nullptr,&start,&size)==ERROR_SUCCESS)item["startType"]=start;
        }
        result.push_back(std::move(item));
    }
    throw std::runtime_error("Present device inventory exceeds its bound");
}
}
