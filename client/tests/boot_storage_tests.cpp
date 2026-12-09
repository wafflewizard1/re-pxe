#include <repxe/boot_storage.hpp>
#include <repxe/windows_trust.hpp>
#include <filesystem>
#include <iostream>
#include <stdexcept>

int main(int argc,char** argv){
    using namespace repxe;
    auto controllers=boot_storage_controllers();
    if(!controllers.is_array()||controllers.size()>256)throw std::runtime_error("Invalid read-only controller inventory");
    auto selected=dell_boot_storage_plan("Dell Inc.",controllers);
    for(const auto& driver:selected)if(!driver.at("required").get<bool>()||driver.at("startType")!=0)throw std::runtime_error("Unbound controller selected");
    std::cout<<controllers.size()<<" present storage controllers; "<<selected.size()<<" Intel OEM boot packages (read-only)\n";
    if(argc==3&&std::string(argv[1])=="--verify-driver-store"){
        unsigned checked=0;
        for(const auto& entry:std::filesystem::recursive_directory_iterator(argv[2])){
            if(!entry.is_regular_file())continue;
            auto ext=entry.path().extension().wstring();
            if(_wcsicmp(ext.c_str(),L".inf")&&_wcsicmp(ext.c_str(),L".sys"))continue;
            if(!trusted_microsoft_windows_file(entry.path()))throw std::runtime_error("Storage file has no trusted Microsoft signature or registered catalog: "+entry.path().string());
            ++checked;
        }
        if(!checked)throw std::runtime_error("No exported storage files checked");
        std::cout<<checked<<" storage INF/SYS catalog members verified\n";
    }
}
