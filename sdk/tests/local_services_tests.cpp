#include "vanta/local_services.hpp"
#include "vanta/sdk/public_services.h"
#include <stdexcept>
using namespace vanta::public_core;
int main(){ LocalServices s(2); if(s.invoke(1,1,{}).status!=ServiceStatus::unsupported)return 1;
 if(!s.add(1,1,[](auto p){return ServiceResult{ServiceStatus::ok,{p.begin(),p.end()}};}))return 2;
 if(s.add(1,1,[](auto){return ServiceResult{};}))return 3;
 const std::uint8_t b[]={1,2,3}; if(s.invoke(1,1,b).status!=ServiceStatus::request_too_large)return 4;
 if(s.invoke(1,1,std::span(b,2)).bytes.size()!=2)return 5;
 s.add(1,2,[](auto){return ServiceResult{ServiceStatus::ok,{1,2,3}};});if(s.invoke(1,2,{}).status!=ServiceStatus::response_too_large)return 6;
 s.add(1,3,[](auto)->ServiceResult{throw std::runtime_error("x");});if(s.invoke(1,3,{}).status!=ServiceStatus::failed)return 7;
}
