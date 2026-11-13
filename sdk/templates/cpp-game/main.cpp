#include "vanta/game.hpp"
#include <iostream>
int main(){vanta::public_core::LocalServices s; s.add(1,1,[](auto b){return vanta::public_core::ServiceResult{vanta::public_core::ServiceStatus::ok,{b.begin(),b.end()}};}); if(s.invoke(1,1,{}).status!=vanta::public_core::ServiceStatus::ok)return 1;std::cout<<"Public local services ready\n";}
