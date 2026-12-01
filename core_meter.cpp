#include "core_meter.h"
#include <pdhmsg.h>

bool CoreMeter::open(CoreActivity& sample) {
    DWORD length=0;
    GetLogicalProcessorInformationEx(RelationProcessorCore,nullptr,&length);
    auto buffer=static_cast<BYTE*>(HeapAlloc(GetProcessHeap(),0,length));
    if(!buffer)return false;
    int low=256, high=-1, physical=0, fast=0;
    DWORD_PTR performance=0,all=0;
    if(GetLogicalProcessorInformationEx(RelationProcessorCore,
           reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buffer),&length)) {
        for(DWORD pos=0;pos<length;){
            auto row=reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buffer+pos);
            if(!row->Size || row->Size>length-pos){physical=0;break;}
            int type=row->Processor.EfficiencyClass;
            if(type<low)low=type;
            if(type>high){high=type;fast=0;performance=0;}
            if(type==high)++fast;
            for(unsigned g=0;g<row->Processor.GroupCount;++g){
                const auto& group=row->Processor.GroupMask[g];
                if(!group.Group){
                    all|=group.Mask;
                    if(type==high)performance|=group.Mask;
                }
            }
            ++physical;pos+=row->Size;
        }
    }
    bool hybrid=physical>0 && low<high;
    if(hybrid && GetActiveProcessorGroupCount()==1){
        sample.pMask=performance;
        sample.eMask=all & ~performance;
    }
    if(hybrid && physical<=CoreActivity::capacity){
        sample.performance=static_cast<BYTE>(fast);
        sample.total=static_cast<BYTE>(physical);
        for(int i=0;i<physical;++i)sample.busy[i]=CoreActivity::unknown;
        if(PdhOpenQueryW(nullptr,0,&query)==ERROR_SUCCESS){
            int p=0,e=fast;
            for(DWORD pos=0;pos<length;){
                auto row=reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buffer+pos);
                auto& core=row->Processor;
                BYTE index=static_cast<BYTE>(core.EfficiencyClass==high?p++:e++);
                for(unsigned g=0;g<core.GroupCount;++g){
                    const auto& group=core.GroupMask[g];
                    for(unsigned bit=0;bit<sizeof(group.Mask)*8;++bit){
                        if(!(group.Mask&(KAFFINITY(1)<<bit)))continue;
                        if(count==CoreActivity::capacity){close();break;}
                        wchar_t path[96];
                        wsprintfW(path,L"\\Processor Information(%u,%u)\\%% Processor Time",group.Group,bit);
                        logical[count].physical=index;
                        PdhAddEnglishCounterW(query,path,0,&logical[count].counter);
                        ++count;
                    }
                    if(!query)break;
                }
                if(!query)break;
                pos+=row->Size;
            }
            if(query)PdhCollectQueryData(query);
        }
    }
    HeapFree(GetProcessHeap(),0,buffer);
    return hybrid;
}
void CoreMeter::poll(CoreActivity& sample) {
    unsigned sum[CoreActivity::capacity]{},valid[CoreActivity::capacity]{},expected[CoreActivity::capacity]{};
    bool fresh=query && PdhCollectQueryData(query)==ERROR_SUCCESS;
    for(int i=0;i<count;++i){
        int core=logical[i].physical;
        ++expected[core];
        PDH_FMT_COUNTERVALUE v{};
        if(fresh && logical[i].counter && !PdhGetFormattedCounterValue(logical[i].counter,PDH_FMT_LONG,nullptr,&v) &&
            (v.CStatus==PDH_CSTATUS_VALID_DATA || v.CStatus==PDH_CSTATUS_NEW_DATA) &&
            v.longValue>=0 && v.longValue<=100){sum[core]+=v.longValue;++valid[core];}
    }
    for(int i=0;i<sample.total;++i)
        sample.busy[i]=valid[i] && valid[i]==expected[i] ? static_cast<BYTE>(sum[i]/valid[i]) : CoreActivity::unknown;
}
void CoreMeter::close() {
    if(query)PdhCloseQuery(query);
    query=nullptr;count=0;
}
