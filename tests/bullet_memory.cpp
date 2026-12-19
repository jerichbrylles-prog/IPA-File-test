#include <windows.h>
#include <psapi.h>
#include <cstdio>
#include <cstdint>
#include <cassert>
using Valid=bool(*)(const void*,size_t);
using Run=uint64_t(*)(const void*,const char*,int,int,double,int,float*,int*,double*);
int main(){
    auto lib=LoadLibraryW(L".\\audit.dll");
    assert(lib);
    auto check=reinterpret_cast<Valid>(GetProcAddress(lib,"valid"));
    auto run=reinterpret_cast<Run>(GetProcAddress(lib,"run"));
    assert(check&&run);
    PROCESS_MEMORY_COUNTERS pm{};
    GetProcessMemoryInfo(GetCurrentProcess(),&pm,sizeof(pm));
    printf("baseline %zu\n",pm.WorkingSetSize);
    for(int cycle=0;cycle<3;cycle++){
        HANDLE f=CreateFileW(L"bullet_db.bin",GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
        assert(f!=INVALID_HANDLE_VALUE);
        auto len=GetFileSize(f,nullptr);
        HANDLE mapping=CreateFileMappingW(f,nullptr,PAGE_READONLY,0,0,nullptr);
        auto p=MapViewOfFile(mapping,FILE_MAP_READ,0,0,0);
        CloseHandle(f);CloseHandle(mapping);
        assert(p && check(p,len) && !check(p,len-1));
        FILE* input=nullptr;fopen_s(&input,"cases.txt","r");assert(input);
        char fen[180];int n=0;
        while(fgets(fen,sizeof(fen),input)){
            int results[3];double ms;
            run(p,fen,-1,0,-1,2000,nullptr,results,&ms);
            assert(!results[2]);++n;
        }
        fclose(input);
        assert(n==500);
        GetProcessMemoryInfo(GetCurrentProcess(),&pm,sizeof(pm));
        printf("lookup peak %zu ",pm.PeakWorkingSetSize);
        assert(UnmapViewOfFile(p));
        MEMORY_BASIC_INFORMATION info{};
        assert(VirtualQuery(p,&info,sizeof(info))&&info.State==MEM_FREE);
        GetProcessMemoryInfo(GetCurrentProcess(),&pm,sizeof(pm));
        printf("released %zu\n",pm.WorkingSetSize);
    }
}
